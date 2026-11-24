class NS_TrialUtils
{
	static bool Begin(ScriptComponent component, IEntity owner, bool serverOnly)
	{
		if (SCR_Global.IsEditMode() || (serverOnly && Replication.IsClient()) || !NS_TestSettings.Get().IsAutomated())
			return false;
		component.SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
		return true;
	}

	static IEntity FirstPlayer()
	{
		PlayerManager manager = GetGame().GetPlayerManager();
		if (!manager)
			return null;
		array<int> players = {};
		manager.GetPlayers(players);
		if (players.IsEmpty())
			return null;
		return manager.GetPlayerControlledEntity(players[0]);
	}

	static IEntity SpawnPrefab(ResourceName prefabName, BaseWorld world, vector position)
	{
		Resource prefab = Resource.Load(prefabName);
		if (!prefab.IsValid())
			return null;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = position;
		return GetGame().SpawnEntityPrefab(prefab, world, params);
	}

	static void ResetBody(IEntity entity, vector position)
	{
		entity.SetOrigin(position);
		Physics body = entity.GetPhysics();
		if (!body)
			return;
		body.SetVelocity(vector.Zero);
		body.SetAngularVelocity(vector.Zero);
		body.SetActive(ActiveState.ACTIVE);
	}

	//! A plain SetOrigin across the map registers as a lethal collision.
	static bool Teleport(IEntity player, vector position)
	{
		BaseGameEntity character = BaseGameEntity.Cast(player);
		if (!character)
			return false;
		vector transform[4];
		player.GetWorldTransform(transform);
		transform[3] = position;
		character.Teleport(transform);
		if (player.GetPhysics())
			player.GetPhysics().SetVelocity(vector.Zero);
		return true;
	}

	static bool IsSwimming(IEntity entity)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		return character && character.GetCharacterController() && character.GetCharacterController().IsSwimming();
	}

	static NS_SeaStateTemplate ReadPreset(int code)
	{
		Resource resource = Resource.Load("{43D3EDF0599D456D}Prefabs/NS_SeaStateController.et");
		IEntityComponentSource controller = SCR_BaseContainerTools.FindComponentSource(resource, "NS_SeaStateComponent");
		BaseContainerList templates;
		if (controller)
			templates = controller.GetObjectArray("m_aTemplates");
		for (int i = 0; templates && i < templates.Count(); i++)
		{
			BaseContainer entry = templates.Get(i);
			int entryCode;
			if (!entry.Get("m_iCode", entryCode) || entryCode != code)
				continue;
			NS_SeaStateTemplate preset = NS_SeaStateTemplate.Cast(BaseContainerTools.CreateInstanceFromContainer(entry));
			if (preset && preset.ReadMaterialPresets())
				return preset;
			return null;
		}
		return null;
	}
}

class NS_TrialCamera
{
	protected SCR_CameraBase m_Camera;
	protected CameraBase m_Previous;

	bool Exists() { return m_Camera != null; }
	vector GetOrigin() { return m_Camera.GetOrigin(); }

	bool IsCurrent()
	{
		CameraManager cameras = GetGame().GetCameraManager();
		return m_Camera && cameras && cameras.CurrentCamera() == m_Camera;
	}

	bool Show(BaseWorld world, float farPlane)
	{
		CameraManager cameras = GetGame().GetCameraManager();
		if (!cameras)
			return false;
		if (!m_Camera)
		{
			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			m_Camera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, world, params));
			if (!m_Camera)
				return false;
			m_Camera.SetFarPlane(farPlane);
			m_Previous = cameras.CurrentCamera();
		}
		if (cameras.CurrentCamera() != m_Camera)
			cameras.SetCamera(m_Camera);
		return true;
	}

	void Aim(vector position, vector aim, float fov, vector up = vector.Up)
	{
		vector transform[4];
		Math3D.DirectionAndUpMatrix((aim - position).Normalized(), up, transform);
		transform[3] = position;
		m_Camera.SetWorldTransform(transform);
		m_Camera.SetFOVDegree(fov);
	}

	void Release()
	{
		if (!m_Camera)
			return;
		if (IsCurrent())
		{
			if (m_Previous && !m_Previous.IsDeleted())
				GetGame().GetCameraManager().SetCamera(m_Previous);
			else
				GetGame().GetCameraManager().SetCamera(null);
		}
		delete m_Camera;
	}
}

class NS_TrialWeather
{
	protected BaseWeatherManagerEntity m_Weather;
	protected bool m_bOverridden;
	protected bool m_bSpeedWasOverridden;
	protected bool m_bDirectionWasOverridden;
	protected float m_fPreviousSpeed;
	protected float m_fPreviousDirection;

	void Capture(BaseWeatherManagerEntity weather)
	{
		m_Weather = weather;
		m_bSpeedWasOverridden = weather.IsWindSpeedOverridden();
		m_bDirectionWasOverridden = weather.IsWindDirectionOverridden();
		m_fPreviousSpeed = weather.GetWindSpeed();
		m_fPreviousDirection = weather.GetWindDirection();
	}

	float GetPreviousSpeed() { return m_fPreviousSpeed; }
	float GetPreviousDirection() { return m_fPreviousDirection; }

	bool Apply(float speed, float direction)
	{
		m_bOverridden = true;
		return m_Weather.SetWindSpeedOverride(true, speed) && m_Weather.SetWindDirectionOverride(true, direction);
	}

	bool Restore()
	{
		if (!m_bOverridden || !m_Weather || m_Weather.IsDeleted())
			return false;
		if (m_bSpeedWasOverridden)
			m_Weather.SetWindSpeedOverride(true, m_fPreviousSpeed);
		else
			m_Weather.SetWindSpeedOverride(false);
		if (m_bDirectionWasOverridden)
			m_Weather.SetWindDirectionOverride(true, m_fPreviousDirection);
		else
			m_Weather.SetWindDirectionOverride(false);
		m_bOverridden = false;
		return true;
	}
}

class NS_RunningHs
{
	protected int m_iCount;
	protected float m_fMean;
	protected float m_fSquaredDeviations;

	void Add(float value)
	{
		m_iCount++;
		float delta = value - m_fMean;
		m_fMean += delta / m_iCount;
		m_fSquaredDeviations += delta * (value - m_fMean);
	}

	void Reset()
	{
		m_iCount = 0;
		m_fMean = 0;
		m_fSquaredDeviations = 0;
	}

	int Count() { return m_iCount; }
	float Mean() { return m_fMean; }
	float Hs() { return 4 * Math.Sqrt(Math.Max(0, m_fSquaredDeviations / m_iCount)); }
}
