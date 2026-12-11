modded class SCR_CharacterCameraHandlerComponent
{
	protected IEntity m_STSCameraVehicle;
	protected ref TraceSphere m_STSCameraTrace;

	override void OnAfterCameraUpdate(float pDt, bool pIsKeyframe, inout vector transformMS[4], inout vector transformWS[4])
	{
		STS_ClipPassengerEye(transformMS, transformWS);
		super.OnAfterCameraUpdate(pDt, pIsKeyframe, transformMS, transformWS);
	}

	protected void STS_ClipPassengerEye(inout vector transformMS[4], inout vector transformWS[4])
	{
		if (IsInThirdPerson() || !CharacterCamera1stPerson.Cast(GetCurrentCamera()) || !m_ControllerComponent.IsWeaponRaised())
			return;
		if (m_ControllerComponent.GetWeaponObstructedState() <= EWeaponObstructedState.UNOBSTRUCTED)
			return;

		STS_Seat seat = STS_VehicleComponent.GetSeatOf(m_OwnerCharacter);
		if (!seat)
			return;

		if (seat.GetVehicle() != m_STSCameraVehicle)
		{
			m_STSCameraVehicle = seat.GetVehicle();
			m_STSCameraTrace = null;
			Vehicle vehicle = Vehicle.Cast(m_STSCameraVehicle);
			if (!vehicle || !HelicopterControllerComponent.Cast(vehicle.GetVehicleController()))
				return;

			m_STSCameraTrace = new TraceSphere();
			m_STSCameraTrace.Flags = TraceFlags.ENTS;
			m_STSCameraTrace.LayerMask = EPhysicsLayerDefs.Projectile;
			m_STSCameraTrace.Radius = 0.1;
		}
		if (!m_STSCameraTrace)
			return;

		// The obstruction pose moves the eyes sideways. Sweep from directly above the seat.
		vector eye = m_OwnerCharacter.CoordToLocal(transformWS[3]);
		m_STSCameraTrace.Start = m_OwnerCharacter.CoordToParent(Vector(0, eye[1], 0));
		m_STSCameraTrace.End = transformWS[3];
		float fraction = m_OwnerCharacter.GetWorld().TraceMove(m_STSCameraTrace, STS_IsAircraftPart);
		if (fraction < 1)
		{
			transformWS[3] = vector.Lerp(m_STSCameraTrace.Start, transformWS[3], fraction);
			transformMS[3] = m_OwnerCharacter.CoordToLocal(transformWS[3]);
		}
	}

	protected bool STS_IsAircraftPart(notnull IEntity entity)
	{
		return entity == m_STSCameraVehicle || entity.GetRootParent() == m_STSCameraVehicle;
	}
}
