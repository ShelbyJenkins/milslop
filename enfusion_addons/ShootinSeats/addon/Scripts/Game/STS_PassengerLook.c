modded class CharacterCamera1stPerson
{
	protected bool m_bSTSCompartmentLook;

	override void OnUpdate(float pDt, out ScriptedCameraItemResult pOutResult)
	{
		STS_Seat seat;
		if (m_ControllerComponent.GetFreeLookInput())
			seat = STS_VehicleComponent.GetSeatOf(m_OwnerCharacter);
		STS_SetCompartmentLook(seat && seat.GetCompartment());
		super.OnUpdate(pDt, pOutResult);
	}

	override void OnDeactivate(ScriptedCameraItem pNextCamera)
	{
		STS_SetCompartmentLook(false);
		super.OnDeactivate(pNextCamera);
	}

	protected void STS_SetCompartmentLook(bool enabled)
	{
		if (enabled == m_bSTSCompartmentLook)
			return;

		m_bSTSCompartmentLook = enabled;
		// The stock first-person vehicle camera lets passengers look down over their shoulder.
		if (enabled)
			m_CharacterHeadAimingComponent.SetPitchLimitReductionMultiplier(0.5);
		else
			m_CharacterHeadAimingComponent.SetPitchLimitReductionMultiplier(1.0);
	}
}
