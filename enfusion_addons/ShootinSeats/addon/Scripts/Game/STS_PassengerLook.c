modded class CharacterCamera1stPerson
{
	protected bool m_bSTSCompartmentLook;
	protected BaseCompartmentSlot m_STSCameraSlot;
	protected float m_fSTSHeight, m_fSTSOffset;

	override void OnUpdate(float pDt, out ScriptedCameraItemResult pOutResult)
	{
		STS_Seat seat = STS_VehicleComponent.GetSeatOf(m_OwnerCharacter);
		BaseCompartmentSlot slot;
		if (seat) slot = seat.GetCompartment();
		STS_SetCompartmentLook(slot && m_ControllerComponent.GetFreeLookInput());
		super.OnUpdate(pDt, pOutResult);
		if (slot != m_STSCameraSlot)
		{
			m_STSCameraSlot = slot;
			m_fSTSHeight = 0;
			m_fSTSOffset = 0;
			if (slot) m_fSTSOffset = STS_CameraOffset(slot.GetOwner());
		}
		if (!slot || CharacterCamera1stPersonVehicle.Cast(this)) return;

		// The vehicle camera applies seat pitch to the view, but keeps the eye offset in bone space.
		float pitch = m_OwnerCharacter.GetLocalYawPitchRoll()[1];
		if (!m_bIgnoreCharacterPitch && !m_UseLookPositionOverrideLS && !float.AlmostEqual(pitch, 0))
		{
			vector rotation[3];
			Math3D.AnglesToMatrix(Vector(0, pitch, 0), rotation);
			pOutResult.m_CameraTM[3] = pOutResult.m_CameraTM[3].InvMultiply3(rotation);
		}

		float target;
		if (!m_ControllerComponent.IsWeaponRaised() && !m_ControllerComponent.IsWeaponADS())
			target = m_fSTSOffset;
		m_fSTSHeight = Math.Lerp(m_fSTSHeight, target, Math.Min(1, pDt * 20));
		pOutResult.m_CameraTM[3] = pOutResult.m_CameraTM[3] + Vector(0, m_fSTSHeight, 0);
	}

	// Attached passengers no longer get the vehicle camera's height offset.
	protected float STS_CameraOffset(IEntity owner)
	{
		SCR_VehicleCameraDataComponent camera = SCR_VehicleCameraDataComponent.Cast(owner.FindComponent(SCR_VehicleCameraDataComponent));
		if (!camera) return 0;
		SCR_VehicleCameraDataComponentClass data = SCR_VehicleCameraDataComponentClass.Cast(camera.GetComponentData(owner));
		if (!data) return 0;
		return data.m_fFirstPersonHeightOffset;
	}

	override void OnDeactivate(ScriptedCameraItem pNextCamera)
	{
		m_fSTSHeight = 0;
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
