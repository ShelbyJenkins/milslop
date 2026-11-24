[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Observes the two original floating spheres and compares equal impulses")]
class NS_FloatingPropsTrialComponentClass : ScriptComponentClass {}

class NS_FloatingPropsTrialComponent : ScriptComponent
{
	protected IEntity m_Light;
	protected IEntity m_Heavy;
	protected ref NS_TrialCamera m_Camera = new NS_TrialCamera();
	protected TimeAndWeatherManagerEntity m_Weather;
	protected bool m_bPreviousWindOverride;
	protected float m_fPreviousWind;
	protected float m_fStarted = -1;
	protected float m_fFindStarted = -1;
	protected float m_fPlayerReady = -1;
	protected float m_fImpulseAt = -1;
	protected int m_iSecond = -1;
	protected bool m_bImpulse;
	protected bool m_bCapture;
	protected bool m_bMotionCapture;
	protected bool m_bEditorOpened;
	protected bool m_bBrowserOpened;
	protected bool m_bBrowserCapture;
	protected bool m_bDone;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (NS_TrialUtils.Begin(this, owner, false))
			Print(string.Format("NS_FLOAT event=init client=%1", Replication.IsClient()), LogLevel.DEBUG);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_Weather)
			m_Weather.SetWindSpeedOverride(m_bPreviousWindOverride, m_fPreviousWind);
		m_Camera.Release();
		super.OnDelete(owner);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bDone)
			return;
		if (!m_Light || !m_Heavy)
		{
			if (m_fFindStarted < 0)
				m_fFindStarted = owner.GetWorld().GetWorldTime() * 0.001;
			if (!m_Light)
				m_Light = owner.GetWorld().FindEntityByName("NS_LightSphere");
			if (!m_Heavy)
				m_Heavy = owner.GetWorld().FindEntityByName("NS_HeavySphere");
		}
		if (!m_Light || !m_Heavy)
		{
			if (owner.GetWorld().GetWorldTime() * 0.001 - m_fFindStarted >= 10)
			{
				Print(string.Format("NS_FLOAT event=error reason=missing_fixture_sphere client=%1 light=%2 heavy=%3", Replication.IsClient(), m_Light != null, m_Heavy != null), LogLevel.ERROR);
				m_bDone = true;
			}
			return;
		}
		if (m_fStarted < 0)
		{
			m_fStarted = owner.GetWorld().GetWorldTime() * 0.001;
			Print(string.Format("NS_FLOAT event=ready client=%1", Replication.IsClient()), LogLevel.NORMAL);
			ChimeraWorld world = ChimeraWorld.CastFrom(owner.GetWorld());
			m_Weather = world.GetTimeAndWeatherManager();
			m_bPreviousWindOverride = m_Weather.IsWindSpeedOverridden();
			m_fPreviousWind = m_Weather.GetWindSpeed();
			m_Weather.SetWindSpeedOverride(true, 20);
			Print(string.Format("NS_FLOAT event=wind client=%1 speed=%2", Replication.IsClient(), m_Weather.GetWindSpeed()), LogLevel.DEBUG);
		}
		EnsureCamera(owner);
		float elapsed = owner.GetWorld().GetWorldTime() * 0.001 - m_fStarted;
		int second = Math.Floor(elapsed);
		if (second != m_iSecond && second % 5 == 0)
		{
			m_iSecond = second;
			Observe("light", m_Light, elapsed);
			Observe("heavy", m_Heavy, elapsed);
		}
		if (!m_bCapture && elapsed >= 7 && m_Camera.Exists())
		{
			FileIO.MakeDirectory("$profile:FloatingProps");
			System.MakeScreenshot("$profile:FloatingProps/afloat");
			m_bCapture = true;
		}
		if (!Replication.IsClient() && m_fPlayerReady < 0)
		{
			IEntity player = NS_TrialUtils.FirstPlayer();
			if (player)
			{
				m_fPlayerReady = elapsed;
				SCR_EditorManagerCore core = SCR_EditorManagerCore.Cast(SCR_EditorManagerCore.GetInstance(SCR_EditorManagerCore));
				if (core)
				{
					SCR_EditorManagerEntity editor = core.GetEditorManager(GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(player));
					if (editor)
						editor.AddEditorModes(EEditorModeAccess.BASE, EEditorMode.EDIT);
				}
			}
		}
		if (!m_bImpulse && m_fPlayerReady >= 0 && elapsed >= m_fPlayerReady + 10 && !Replication.IsClient())
		{
			Kick("light", m_Light);
			Kick("heavy", m_Heavy);
			m_bImpulse = true;
			m_fImpulseAt = elapsed;
		}
		if (Replication.IsClient())
		{
			if (!m_bMotionCapture && elapsed >= 23)
			{
				System.MakeScreenshot("$profile:FloatingProps/after-contact");
				m_bMotionCapture = true;
			}
			if (elapsed >= 30)
				InspectEditor(elapsed);
		}
		bool complete = Replication.IsClient() && elapsed >= 45;
		complete = complete || (m_fImpulseAt >= 0 && elapsed >= m_fImpulseAt + 20);
		if (complete)
		{
			Print(string.Format("NS_FLOAT event=complete client=%1", Replication.IsClient()), LogLevel.NORMAL);
			m_bDone = true;
		}
	}

	protected void InspectEditor(float elapsed)
	{
		SCR_EditorManagerEntity editor = SCR_EditorManagerEntity.GetInstance();
		if (!editor || !editor.FindModeEntity(EEditorMode.EDIT))
			return;
		if (!m_bEditorOpened)
		{
			editor.SetCurrentMode(EEditorMode.EDIT);
			editor.Open();
			m_bEditorOpened = true;
		}
		if (!m_bBrowserOpened && elapsed >= 33)
		{
			SCR_EditorModeEntity mode = editor.FindModeEntity(EEditorMode.EDIT);
			SCR_PlacingEditorComponent placing = SCR_PlacingEditorComponent.Cast(mode.FindComponent(SCR_PlacingEditorComponent));
			SCR_ContentBrowserEditorComponent browser = SCR_ContentBrowserEditorComponent.Cast(mode.FindComponent(SCR_ContentBrowserEditorComponent));
			int light = placing.GetPrefabID("{635BA10C871CEBD7}Prefabs/Props/NS_BeachBall.et");
			int heavy = placing.GetPrefabID("{5DE79DB943C1AB08}Prefabs/Props/NS_HeavyFloatSphere.et");
			Print(string.Format("NS_FLOAT event=editor_registry light=%1 heavy=%2", light, heavy), LogLevel.DEBUG);
			SCR_EditableEntityUIInfo lightInfo = browser.GetInfo(light);
			SCR_EditableEntityUIInfo heavyInfo = browser.GetInfo(heavy);
			if (lightInfo && heavyInfo)
				Print(string.Format("NS_FLOAT event=editor_names light=%1 heavy=%2", lightInfo.GetName(), heavyInfo.GetName()), LogLevel.DEBUG);
			SCR_EditorContentBrowserSaveStateData state = new SCR_EditorContentBrowserSaveStateData();
			array<EEditableEntityLabel> labels = {EEditableEntityLabel.CONTENT_MODDED};
			state.SetLabels(labels, false);
			m_bBrowserOpened = browser.OpenBrowserState(state);
		}
		if (m_bBrowserOpened && !m_bBrowserCapture && elapsed >= 38)
		{
			System.MakeScreenshot("$profile:FloatingProps/game-master");
			m_bBrowserCapture = true;
		}
	}

	protected void Observe(string label, IEntity entity, float elapsed)
	{
		Physics body = entity.GetPhysics();
		BuoyancyComponent buoyancy = BuoyancyComponent.Cast(entity.FindComponent(BuoyancyComponent));
		RplComponent rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (!body || !buoyancy || !rpl)
		{
			Print(string.Format("NS_FLOAT event=error body=%1 reason=missing_physics_buoyancy_replication physics=%2 buoyancy=%3 replication=%4 entity=%5", label, body != null, buoyancy != null, rpl != null, entity), LogLevel.ERROR);
			return;
		}
		vector position = entity.GetOrigin();
		float water = entity.GetWorld().GetOceanHeight(position[0], position[2]);
		string line = string.Format("NS_FLOAT event=sample client=%1 body=%2 t=%3 mass=%4 wet=%5 y=%6 water=%7 velocity=%8", Replication.IsClient(), label, elapsed, body.GetMass(), buoyancy.IsInWater(), position[1], water, body.GetVelocity());
		NwkMovementComponent movement = NwkMovementComponent.Cast(entity.FindComponent(NwkMovementComponent));
		Print(line + string.Format(" owner=%1 proxy=%2 x=%3 simulation=%4 interpolating=%5 dynamic=%6", rpl.IsOwner(), rpl.IsProxy(), position[0], movement.IsSimulationEnabled(), movement.IsInterpolating(), body.IsDynamic()), LogLevel.DEBUG);
	}

	protected void Kick(string label, IEntity entity)
	{
		Physics body = entity.GetPhysics();
		if (!body)
			return;
		vector before = body.GetVelocity();
		body.ApplyImpulse("1 0 0");
		Print(string.Format("NS_FLOAT event=impulse body=%1 mass=%2 before=%3 after=%4", label, body.GetMass(), before, body.GetVelocity()), LogLevel.NORMAL);
	}

	protected void EnsureCamera(IEntity owner)
	{
		if (System.IsConsoleApp() || m_Camera.Exists())
			return;
		PlayerController controller = GetGame().GetPlayerController();
		if (!controller || !controller.GetControlledEntity() || !m_Camera.Show(owner.GetWorld(), 2000))
			return;
		m_Camera.Aim(Vector(1232, 2.2, 6905), Vector(1232, 0.1, 6900), 45);
		Print("NS_FLOAT event=camera_ready", LogLevel.DEBUG);
	}
}
