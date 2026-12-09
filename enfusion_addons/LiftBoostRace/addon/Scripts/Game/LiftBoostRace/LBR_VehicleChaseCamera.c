modded class SCR_VehicleCameraDataComponentClass
{
	[Attribute("0", UIWidgets.EditBox, "Maximum speed at which the chase camera follows vehicle heading, in degrees per second. Zero uses the stock follow behavior.", "0 inf 1", category: "Lift, Boost, Race")]
	float m_fLBRMaxFollowYawSpeed;
}

modded class CharacterCamera3rdPersonVehicle
{
	protected float m_fLBRMaxFollowYawSpeed;
	protected float m_fLBRFollowYaw;

	override void InitCameraData()
	{
		super.InitCameraData();
		m_fLBRMaxFollowYawSpeed = 0;
		if (!m_OwnerVehicle || !m_pCompartment)
			return;

		SCR_VehicleCameraDataComponentClass data = SCR_VehicleCameraDataComponentClass.Cast(m_pCompartment.GetOwner().FindComponentData(SCR_VehicleCameraDataComponentClass));
		if (!data || !data.m_bOverrideVehicleSettings)
			data = SCR_VehicleCameraDataComponentClass.Cast(m_OwnerVehicle.FindComponentData(SCR_VehicleCameraDataComponentClass));
		if (data)
			m_fLBRMaxFollowYawSpeed = data.m_fLBRMaxFollowYawSpeed;
		m_fLBRFollowYaw = m_OwnerVehicle.GetYawPitchRoll()[0];
	}

	override void OnUpdate(float pDt, out ScriptedCameraItemResult pOutResult)
	{
		super.OnUpdate(pDt, pOutResult);
		if (m_fLBRMaxFollowYawSpeed <= 0 || !m_OwnerVehicle)
			return;

		float vehicleYaw = m_OwnerVehicle.GetYawPitchRoll()[0];
		float delta = SCR_Math.FixAngle(vehicleYaw - m_fLBRFollowYaw, 180);
		float maxStep = m_fLBRMaxFollowYawSpeed * pDt;
		float correction = Math.Clamp(delta, -maxStep, maxStep) - delta;
		m_fLBRFollowYaw = vehicleYaw + correction;
		if (correction == 0)
			return;

		// Offset only the vehicle's turn so the player can still look around freely.
		vector yawRotation[3];
		Math3D.AnglesToMatrix(Vector(correction, 0, 0), yawRotation);
		Math3D.MatrixMultiply3(yawRotation, pOutResult.m_CameraTM, pOutResult.m_CameraTM);
	}
}
