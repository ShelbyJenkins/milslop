[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Seven party guests and every light on")]
class MS_PartyBoatComponentClass : ScriptComponentClass {}

class MS_PartyBoatComponent : ScriptComponent
{
	protected ref array<IEntity> m_aGuests = {};

	override void OnPostInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode(owner) && !Replication.IsClient())
			GetGame().GetCallqueue().CallLater(InitializeParty, 250);
	}

	protected void InitializeParty()
	{
		IEntity boat = GetOwner();
		Resource resource = Resource.Load("{B54D325FC0492911}Configs/OPZO_BodyIdentityCatalog.conf");
		OPZO_BodyIdentityCatalog catalog = OPZO_BodyIdentityCatalog.Cast(BaseContainerTools.CreateInstanceFromContainer(resource.GetResource().ToBaseContainer()));
		SwitchOnLights(boat);
		float hue = Math.RandomFloat(0, 360);
		IEntity child = boat.GetChildren();
		while (child)
		{
			IEntity next = child.GetSibling();
			MS_PartyBoatGuestComponent guest = MS_PartyBoatGuestComponent.Cast(child.FindComponent(MS_PartyBoatGuestComponent));
			if (guest)
			{
				m_aGuests.Insert(child);
				boat.RemoveChild(child, true);
				guest.InitializeGuest(boat, catalog, hue);
			}
			else
			{
				SwitchOnLights(child);
			}
			child = next;
		}
		PrintFormat("MS_PARTY_BOAT READY guests=%1", m_aGuests.Count(), level: LogLevel.DEBUG);
	}

	// Sets each type directly, so the exclusive navigation and anchor switch positions are both on.
	protected void SwitchOnLights(IEntity part)
	{
		BaseLightManagerComponent lights = BaseLightManagerComponent.Cast(part.FindComponent(BaseLightManagerComponent));
		if (!lights)
			return;

		array<BaseLightSlot> slots = {};
		lights.GetLights(slots);
		foreach (BaseLightSlot slot : slots)
			lights.SetLightsState(slot.GetLightType(), true);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(InitializeParty);
		foreach (IEntity guest : m_aGuests)
		{
			if (guest && !guest.IsDeleted())
				RplComponent.DeleteRplEntity(guest, false);
		}
	}
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Party guest in randomly colored swimwear. An empty boat seat name keeps them standing.")]
class MS_PartyBoatGuestComponentClass : ScriptComponentClass {}

class MS_PartyBoatGuestComponent : ScriptComponent
{
	[Attribute("2", UIWidgets.ComboBox, "Guest gender", enums: ParamEnumArray.FromEnum(OPZO_BodyIdentityGender))]
	protected OPZO_BodyIdentityGender m_eGender;

	[Attribute(desc: "Catalina compartment name; leave empty for a standing guest")]
	protected string m_sSeat;
	[Attribute("0", UIWidgets.ComboBox, "Pose when used in a beach party; place a sitting guest where the hips rest on the seat", enums: ParamEnumArray.FromEnum(MS_BeachPartyPose))]
	protected MS_BeachPartyPose m_eBeachPose;
	// Gestures graph value for the sit_bed loop, the pose of the base-game chair emote.
	// It sits the hips right of and behind the character root, body turned left.
	protected static const int SIT_ON_SEAT = 8;
	protected static const vector SEAT_HIPS = "0.1 0 -0.66";
	protected static const float SEAT_TURN = 7.6;
	protected static const float SEAT_TOLERANCE = 0.1;
	protected static const float SWIMSUIT_SATURATION = 0.85;
	// Golden-angle steps keep every guest at one party far apart in color.
	protected static const float SWIMSUIT_HUE_STEP = 137.508;
	protected bool m_bBeachGuest;
	protected vector m_vSeat;
	protected vector m_aSpawnTransform[4];

	bool IsBeachGuest() { return m_bBeachGuest; }

	override void OnPostInit(IEntity owner)
	{
		// Preserve the authored pose before character physics runs while parented.
		owner.GetLocalTransform(m_aSpawnTransform);
	}

	void InitializeGuest(IEntity boat, OPZO_BodyIdentityCatalog catalog, inout float hue)
	{
		if (!RandomizeIdentity(catalog, hue))
			return;

		PlaceOnBoat(boat);
	}

	protected bool RandomizeIdentity(OPZO_BodyIdentityCatalog catalog, inout float hue)
	{
		array<ref OPZO_BodyIdentityProfile> profiles = {};
		foreach (OPZO_BodyIdentityProfile profile : catalog.m_aProfiles)
		{
			if (profile.m_eGender == m_eGender)
				profiles.Insert(profile);
		}
		if (profiles.IsEmpty())
		{
			PrintFormat("MS_PARTY_BOAT no unused identity for %1", GetOwner(), level: LogLevel.ERROR);
			return false;
		}

		OPZO_BodyIdentityProfile selected = profiles.GetRandomElement();
		SCR_CharacterIdentityComponent identityComponent = SCR_CharacterIdentityComponent.Cast(GetOwner().FindComponent(SCR_CharacterIdentityComponent));
		Identity identity = identityComponent.GetIdentity();
		VisualIdentity visual = identity.GetVisualIdentity();
		visual.SetHead(selected.m_rHead);
		bool swimsuit = !selected.m_rSwimsuitBody.IsEmpty();
		if (swimsuit)
			visual.SetBody(selected.m_rSwimsuitBody);
		else
			visual.SetBody(selected.m_rBody);
		identity.SetVisualIdentity(visual);
		identityComponent.SetIdentity(identity);
		identityComponent.CommitChanges();
		if (m_eGender == OPZO_BodyIdentityGender.MEN)
		{
			InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(GetOwner().FindComponent(InventoryStorageManagerComponent));
			inventory.TrySpawnPrefabToStorage("{C5CA10467AE443FB}Prefabs/Characters/HeadGear/MS_CowboyHat.et", null, -1, EStoragePurpose.PURPOSE_LOADOUT_PROXY);
		}
		MS_WarmupGarmentColorComponent color = MS_WarmupGarmentColorComponent.Cast(GetOwner().FindComponent(MS_WarmupGarmentColorComponent));
		if (swimsuit && color)
		{
			int red, green, blue;
			TW_RainbowColor.GetRgb255ForHue(hue, SWIMSUIT_SATURATION, 1, red, green, blue);
			hue += SWIMSUIT_HUE_STEP;
			color.SetPackedColor(ARGB(255, red, green, blue));
		}
		// Each party loads its own catalog copy, so its guests never share a face.
		catalog.m_aProfiles.RemoveItem(selected);
		return true;
	}

	protected void PlaceOnBoat(IEntity boat)
	{
		if (m_sSeat.IsEmpty())
		{
			vector boatTransform[4], spawnTransform[4];
			boat.GetWorldTransform(boatTransform);
			Math3D.MatrixMultiply4(boatTransform, m_aSpawnTransform, spawnTransform);
			ChimeraCharacter.Cast(GetOwner()).Teleport(spawnTransform);
			SCR_CompartmentAccessComponent.Cast(GetOwner().FindComponent(SCR_CompartmentAccessComponent)).CBM_BeginDeckPlacement(boat, m_aSpawnTransform[3]);
			GetGame().GetCallqueue().CallLater(KeepEmoting, 1000, true);
			return;
		}

		BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(boat.FindComponent(BaseCompartmentManagerComponent));
		array<BaseCompartmentSlot> seats = {};
		manager.GetCompartments(seats);
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(GetOwner().FindComponent(SCR_CompartmentAccessComponent));
		foreach (BaseCompartmentSlot seat : seats)
		{
			if (seat.GetCompartmentName() == m_sSeat)
			{
				if (!access.MoveInVehicle(boat, seat.GetType(), false, seat))
					PrintFormat("MS_PARTY_BOAT could not enter %1", m_sSeat, level: LogLevel.ERROR);
				return;
			}
		}
		PrintFormat("MS_PARTY_BOAT missing seat %1", m_sSeat, level: LogLevel.ERROR);
	}

	void InitializeBeachGuest(IEntity parent, OPZO_BodyIdentityCatalog catalog, inout float hue)
	{
		if (!RandomizeIdentity(catalog, hue))
			return;

		vector parentTransform[4], spawnTransform[4];
		parent.GetWorldTransform(parentTransform);
		Math3D.MatrixMultiply4(parentTransform, m_aSpawnTransform, spawnTransform);
		// The guest is authored where the hips sit, facing the way the body faces.
		if (m_eBeachPose == MS_BeachPartyPose.SITTING)
		{
			float turn = SEAT_TURN * Math.DEG2RAD;
			vector right = spawnTransform[0] * Math.Cos(turn) - spawnTransform[2] * Math.Sin(turn);
			vector forward = spawnTransform[2] * Math.Cos(turn) + spawnTransform[0] * Math.Sin(turn);
			spawnTransform[0] = right;
			spawnTransform[2] = forward;
			spawnTransform[3] = spawnTransform[3] - right * SEAT_HIPS[0] - forward * SEAT_HIPS[2];
		}
		ChimeraCharacter.Cast(GetOwner()).Teleport(spawnTransform);
		m_vSeat = spawnTransform[3];
		m_bBeachGuest = true;
		GetGame().GetCallqueue().CallLater(KeepEmoting, 1000, true);
	}

	protected void KeepEmoting()
	{
		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(GetOwner().FindComponent(SCR_CharacterControllerComponent));
		if (controller.IsDead())
		{
			GetGame().GetCallqueue().Remove(KeepEmoting);
			return;
		}
		if (m_bBeachGuest && m_eBeachPose == MS_BeachPartyPose.LYING)
		{
			if (controller.GetStance() != ECharacterStance.PRONE)
				controller.SetStanceChange(ECharacterStanceChange.STANCECHANGE_TOPRONE);
			return;
		}

		if (controller.IsLoitering())
			return;

		// A seated guest knocked off the seat stands up instead.
		if (m_bBeachGuest && m_eBeachPose == MS_BeachPartyPose.SITTING && vector.DistanceSqXZ(GetOwner().GetOrigin(), m_vSeat) < SEAT_TOLERANCE * SEAT_TOLERANCE)
		{
			vector seat[4];
			GetOwner().GetWorldTransform(seat);
			controller.StartLoitering(null, SIT_ON_SEAT, true, false, false, seat);
			return;
		}
		controller.StartLoitering(null, ELoiteringType.LOITERING, true, false, false);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(KeepEmoting);
	}
}

modded class SCR_EditableCharacterComponent
{
	override void OnParentEntityChanged(SCR_EditableEntityComponent parentEntity, SCR_EditableEntityComponent parentEntityPrev, bool changedByUser)
	{
		// Party guests take their authored seats after spawn; native auto-seating runs before RPC registration.
		if (!changedByUser && parentEntity && parentEntity.GetOwner().FindComponent(MS_PartyBoatComponent)
			&& GetOwner().FindComponent(MS_PartyBoatGuestComponent))
			return;

		super.OnParentEntityChanged(parentEntity, parentEntityPrev, changedByUser);
	}
}
