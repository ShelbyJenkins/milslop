[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "MotorPool takeoff from the CBM flight deck beneath this aircraft.")]
class MS_CessnaDeckTakeoffComponentClass : MP_AircraftTakeoffComponentClass {}

class MS_CessnaDeckTakeoffComponent : MP_AircraftTakeoffComponent
{
	protected override IEntity FindSurface()
	{
		if (!m_sRunwayEntity.IsEmpty()) return super.FindSurface();
		if (!m_Surface && !m_bSurfaceFound)
		{
			CBM_FlightDeckComponent deck = CBM_FlightDeckComponent.DeckBelow(m_Plane);
			if (deck) m_Surface = deck.GetOwner();
			m_bSurfaceFound = m_Surface != null;
		}
		return m_Surface;
	}
}
