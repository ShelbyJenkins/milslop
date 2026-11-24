// A control surface keeps a share of its authority by damage state, the way a
// helicopter rotor keeps a share of its force; destroyed, it stops responding.
class ACS_CessnaControlSurfaceHitZone : SCR_VehicleHitZone
{
	[Attribute("0", UIWidgets.ComboBox, "Flight-model control axis of the surface.", "", ParamEnumArray.FromEnum(PFC_ControlAxis))]
	protected int m_iControlAxis;

	[Attribute("0", UIWidgets.CheckBox, "On the airplane's right side; leave off for left and centre surfaces.")]
	protected bool m_bRightSide;

	[Attribute("0.9", UIWidgets.Slider, "Authority with minor damage.", "0 1 0.01")]
	protected float m_fEfficiencyMinor;

	[Attribute("0.8", UIWidgets.Slider, "Authority with major damage.", "0 1 0.01")]
	protected float m_fEfficiencyMajor;

	[Attribute("0.6", UIWidgets.Slider, "Authority with critical damage.", "0 1 0.01")]
	protected float m_fEfficiencyCritical;

	bool Covers(int axis, vector position)
	{
		return axis == m_iControlAxis && (position[0] > 0.01) == m_bRightSide;
	}

	float GetEfficiency()
	{
		EDamageState state = GetDamageState();
		if (state == EDamageState.DESTROYED)
			return 0;
		if (state == EDamageState.STATE3)
			return m_fEfficiencyCritical;
		if (state == EDamageState.STATE2)
			return m_fEfficiencyMajor;
		if (state == EDamageState.STATE1)
			return m_fEfficiencyMinor;
		return 1;
	}

	override void OnDamageStateChanged(EDamageState newState, EDamageState previousDamageState, bool isJIP)
	{
		super.OnDamageStateChanged(newState, previousDamageState, isJIP);
		PFC_FlightModel flight = PFC_FlightModel.Cast(GetOwner().FindComponent(PFC_FlightModel));
		if (flight)
			flight.ACS_ApplySurfaceDamage(this);
	}
}

modded class PFC_AeroSurface
{
	float m_fACSEfficiency = 1;

	// The fixed part of the surface keeps lifting; only the pilot's deflection weakens.
	override void SetFlapAngle(float deg)
	{
		super.SetFlapAngle(deg * m_fACSEfficiency);
	}
}

modded class PFC_FlightModel
{
	void ACS_ApplySurfaceDamage(ACS_CessnaControlSurfaceHitZone zone)
	{
		int matched;
		for (int i = 0; i < m_aSurfaces.Count(); i++)
		{
			if (zone.Covers(m_aSurfaceAxes[i], m_aSurfaces[i].GetLocalPosition()))
			{
				m_aSurfaces[i].m_fACSEfficiency = zone.GetEfficiency();
				matched++;
			}
		}
		// The flight model builds its surfaces at init, so damage should never come first.
		if (matched == 0 && (!m_aSurfaces.IsEmpty() || zone.GetEfficiency() < 1))
			PrintFormat("Armed Cessna control surfaces: hit zone %1 matches no flight-model surface", zone.GetName(), level: LogLevel.ERROR);
	}

	// Where the flight-model surface a hit zone covers sits on the airplane.
	bool ACS_GetSurfacePosition(ACS_CessnaControlSurfaceHitZone zone, out vector position)
	{
		for (int i = 0; i < m_aSurfaces.Count(); i++)
		{
			position = m_aSurfaces[i].GetLocalPosition();
			if (zone.Covers(m_aSurfaceAxes[i], position))
				return true;
		}
		return false;
	}
}

modded class SCR_VehicleDamageManagerComponent
{
	// Crash damage is shared among the zones near the contact, measured from their colliders.
	// The Cessna model's surface colliders all report the airplane's centre, so surface zones
	// are measured from the flight-model surfaces they cover instead.
	override int GetSurroundingHitzones(vector position, notnull Physics physics, float maxDistance, EDamageType damageType, out notnull array<HitZone> outHitZones, out float hitZonesDistancePercentSum = 0, out map<HitZone, float> outHitZoneDistanceProcentageMap = null)
	{
		super.GetSurroundingHitzones(position, physics, maxDistance, damageType, outHitZones, hitZonesDistancePercentSum, outHitZoneDistanceProcentageMap);
		PFC_FlightModel flight = PFC_FlightModel.Cast(GetOwner().FindComponent(PFC_FlightModel));
		if (!flight || !outHitZoneDistanceProcentageMap)
			return outHitZones.Count();

		array<HitZone> zones = {};
		GetAllHitZones(zones);
		foreach (HitZone zone : zones)
		{
			ACS_CessnaControlSurfaceHitZone surfaceZone = ACS_CessnaControlSurfaceHitZone.Cast(zone);
			if (!surfaceZone)
				continue;

			float percent;
			if (outHitZoneDistanceProcentageMap.Find(zone, percent))
			{
				hitZonesDistancePercentSum -= percent;
				outHitZoneDistanceProcentageMap.Remove(zone);
				outHitZones.RemoveItem(zone);
			}
			vector local;
			if (zone.GetDamageState() == EDamageState.DESTROYED || zone.GetBaseDamageMultiplier() == 0 || zone.GetDamageMultiplier(damageType) == 0 || !flight.ACS_GetSurfacePosition(surfaceZone, local))
				continue;

			float distance = vector.Distance(position, GetOwner().CoordToParent(local));
			if (distance > maxDistance)
				continue;

			percent = 1 - distance / maxDistance;
			hitZonesDistancePercentSum += percent;
			outHitZoneDistanceProcentageMap.Insert(zone, percent);
			outHitZones.Insert(zone);
		}
		return outHitZones.Count();
	}
}
