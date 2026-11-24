[ComponentEditorProps(category: "GameScripted/Montique", description: "Lights and tilts a helm rocker switch with a light or anchor state on its boat.")]
class MTQ_RockerSwitchComponentClass : ScriptGameComponentClass
{
}

//! A rocker is a separate slot part whose origin is on its pivot, modelled at rest in its OFF
//! position. It shows a light type of the boat's light manager or of a part in another boat slot,
//! or else an anchor. Both replicate their state; each rendering client reads it every 0.1 s,
//! lights the rocker while it is on, and tilts the rocker about its local x.
class MTQ_RockerSwitchComponent : ScriptGameComponent
{
	[Attribute(SCR_Enum.GetDefault(ELightType.NoLight), UIWidgets.ComboBox, "Light type this rocker shows. NoLight shows the anchor instead.", enums: ParamEnumArray.FromEnum(ELightType))]
	protected ELightType m_eLightType;

	[Attribute("", UIWidgets.EditBox, "Boat slot whose attached part's light manager holds the light type. Empty uses the boat's own light manager.")]
	protected string m_sLightSlot;

	[Attribute("", UIWidgets.EditBox, "Boat-local Anchor Id of the anchor whose lowered state this rocker shows when it shows no light type.")]
	protected string m_sAnchorId;

	[Attribute("5", UIWidgets.EditBox, "Emissive multiplier while on. The rocker is dark while off.", params: "0 1000 1")]
	protected int m_iLitMultiplier;

	[Attribute("1 0.5 0.2 1", UIWidgets.ColorPicker, "Glow colour while on, applied over the rocker's own colour.")]
	protected ref Color m_LitColor;

	[Attribute("14", UIWidgets.EditBox, "ON tilt from the modelled OFF rest, in degrees. Positive turns the rocker's top into the panel.", params: "-45 45 0.1")]
	protected float m_fOnDegrees;

	[Attribute("0.08", UIWidgets.EditBox, "Seconds a flip takes. Zero snaps.", params: "0 1 0.01")]
	protected float m_fFlipSeconds;

	protected static const float REFRESH_SECONDS = 0.1;
	//! Polls without the light manager or anchor before it is reported missing; slot parts and the
	//! anchor can attach after the rocker.
	protected static const int GRACE_POLLS = 10;

	protected ParametricMaterialInstanceComponent m_Material;
	protected BaseLightManagerComponent m_LightManager;
	protected PM_BoatAnchorComponent m_Anchor;
	protected bool m_bHasRest;
	//! Slot-authored local transform, the OFF rest the tilt turns about the rocker's local x.
	protected vector m_vRest[4];
	protected bool m_bOn;
	//! 0 at the OFF rest, 1 at the full ON tilt.
	protected float m_fTilt;
	protected float m_fUntilRefresh;
	protected int m_iMisses;

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || System.IsConsoleApp())
			return;

		m_Material = ParametricMaterialInstanceComponent.Cast(owner.FindComponent(ParametricMaterialInstanceComponent));
		if (!m_Material)
		{
			Warn(owner, "has no ParametricMaterialInstanceComponent to glow with");
			return;
		}

		if (m_eLightType == ELightType.NoLight && m_sAnchorId.IsEmpty())
		{
			Warn(owner, "names neither a light type nor an Anchor Id");
			return;
		}

		m_Material.SetEmissiveColor(m_LitColor.PackToInt());
		owner.SetFlags(EntityFlags.ACTIVE);
		SetEventMask(owner, EntityEvent.FRAME);
	}

	//------------------------------------------------------------------------------------------------
	override bool OnTicksOnRemoteProxy()
	{
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		// Slot parts attach after component initialisation.
		IEntity boat = owner.GetParent();
		if (!boat)
			return;

		if (!m_bHasRest)
		{
			owner.GetLocalTransform(m_vRest);
			m_bHasRest = true;
		}

		m_fUntilRefresh -= timeSlice;
		if (m_fUntilRefresh <= 0)
		{
			m_fUntilRefresh = REFRESH_SECONDS;
			bool on = ReadState(owner, boat);
			if (on != m_bOn)
			{
				m_bOn = on;
				int multiplier;
				if (on)
					multiplier = Math.ClampInt(m_iLitMultiplier, 0, 1000);

				m_Material.SetEmissiveMultiplier(multiplier);
			}
		}

		float target;
		if (m_bOn)
			target = 1;

		if (m_fTilt == target)
			return;

		if (m_fFlipSeconds <= 0)
			m_fTilt = target;
		else if (m_fTilt < target)
			m_fTilt = Math.Min(m_fTilt + timeSlice / m_fFlipSeconds, target);
		else
			m_fTilt = Math.Max(m_fTilt - timeSlice / m_fFlipSeconds, target);

		// Turning the rocker's up toward its forward (+z, into the panel) brings its top in.
		float radians = m_fTilt * m_fOnDegrees * Math.DEG2RAD;
		float cos = Math.Cos(radians);
		float sin = Math.Sin(radians);
		vector tilted[4];
		tilted[0] = m_vRest[0];
		tilted[1] = m_vRest[1] * cos + m_vRest[2] * sin;
		tilted[2] = m_vRest[2] * cos - m_vRest[1] * sin;
		tilted[3] = m_vRest[3];
		owner.SetLocalTransform(tilted);
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the shown light type is on, or else whether the shown anchor is lowered.
	protected bool ReadState(IEntity owner, IEntity boat)
	{
		if (m_eLightType != ELightType.NoLight)
		{
			if (!m_LightManager)
			{
				m_LightManager = FindLightManager(boat);
				if (!m_LightManager)
				{
					m_iMisses++;
					if (m_iMisses == GRACE_POLLS)
					{
						ClearEventMask(owner, EntityEvent.FRAME);
						// A wreck's spotlight part no longer resolves; its slot is not misnamed.
						SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(boat.FindComponent(SCR_DamageManagerComponent));
						if (damage && damage.GetState() == EDamageState.DESTROYED)
							return false;

						string holder = "its boat";
						if (!m_sLightSlot.IsEmpty())
							holder = string.Format("the part in its boat's slot \"%1\"", m_sLightSlot);

						Warn(owner, string.Format("finds no BaseLightManagerComponent on %1", holder));
					}

					return false;
				}
			}

			return m_LightManager.GetLightsState(m_eLightType);
		}

		if (!m_Anchor)
		{
			m_Anchor = PM_BoatAnchorComponent.FindOnBoat(PM_BoatAnchorComponent.FindBoatBody(boat), m_sAnchorId);
			if (!m_Anchor)
			{
				m_iMisses++;
				if (m_iMisses == GRACE_POLLS)
					Warn(owner, string.Format("finds no anchor with Anchor Id \"%1\" on its boat", m_sAnchorId));

				return false;
			}
		}

		return m_Anchor.IsDeployed();
	}

	//------------------------------------------------------------------------------------------------
	//! The boat's light manager, or that of the part attached to the boat's m_sLightSlot.
	protected BaseLightManagerComponent FindLightManager(IEntity boat)
	{
		IEntity holder = boat;
		if (!m_sLightSlot.IsEmpty())
		{
			SlotManagerComponent slots = SlotManagerComponent.Cast(boat.FindComponent(SlotManagerComponent));
			if (!slots)
				return null;

			EntitySlotInfo slot = slots.GetSlotByName(m_sLightSlot);
			if (!slot)
				return null;

			holder = slot.GetAttachedEntity();
			if (!holder)
				return null;
		}

		return BaseLightManagerComponent.Cast(holder.FindComponent(BaseLightManagerComponent));
	}

	//------------------------------------------------------------------------------------------------
	protected void Warn(IEntity owner, string problem)
	{
		string prefab = "an entity without a prefab";
		EntityPrefabData data = owner.GetPrefabData();
		if (data)
			prefab = data.GetPrefabName();

		Print(string.Format("MTQ_RockerSwitchComponent: %1 %2", prefab, problem), LogLevel.WARNING);
	}
}
