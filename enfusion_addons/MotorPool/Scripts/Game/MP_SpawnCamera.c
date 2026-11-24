enum MP_ESpawnCamera
{
	USE_PAD_SETTING,
	FIRST_PERSON,
	THIRD_PERSON
}

modded class SCR_CompartmentAccessComponent
{
	[RplProp()]
	protected RplId m_MPSpawnCameraVehicleId = RplId.Invalid();
	[RplProp()]
	protected bool m_bMPSpawnCameraThirdPerson;
	protected RplId m_MPAppliedCameraVehicleId = RplId.Invalid();

	void MP_RequestSpawnCamera(IEntity vehicle, bool thirdPerson)
	{
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		if (!replication)
			return;
		m_MPSpawnCameraVehicleId = replication.Id();
		m_bMPSpawnCameraThirdPerson = thirdPerson;
		Replication.BumpMe();
	}

	// Wait for the seat and camera activation, which can restore the previous body's view.
	void MP_ApplySpawnCamera()
	{
		if (!m_MPSpawnCameraVehicleId.IsValid() || m_MPAppliedCameraVehicleId == m_MPSpawnCameraVehicleId)
			return;
		RplComponent vehicle = RplComponent.Cast(Replication.FindItem(m_MPSpawnCameraVehicleId));
		BaseCompartmentSlot seat = GetCompartment();
		if (!vehicle || !seat)
			return;
		IEntity seatedVehicle = seat.GetOwner();
		while (seatedVehicle && seatedVehicle != vehicle.GetEntity())
			seatedVehicle = seatedVehicle.GetParent();
		if (!seatedVehicle)
			return;
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		CharacterControllerComponent controller = character.GetCharacterController();
		if (!controller)
			return;
		CameraHandlerComponent camera = controller.GetCameraHandlerComponent();
		if (!camera)
			return;
		SCR_CharacterCameraHandlerComponent characterCamera = SCR_CharacterCameraHandlerComponent.Cast(camera);
		if (characterCamera && !characterCamera.IsCameraActive())
			return;
		camera.SetThirdPerson(m_bMPSpawnCameraThirdPerson);
		// The engine leaves this audio variable stale for a view switch this close to camera activation.
		AudioSystem.SetVariableByName("GIsThirdPersonCam", m_bMPSpawnCameraThirdPerson, "{A60F08955792B575}Sounds/_SharedData/Variables/GlobalVariables.conf");
		m_MPAppliedCameraVehicleId = m_MPSpawnCameraVehicleId;
	}
}

modded class SCR_PlayerController
{
	override void OnUpdate(float timeSlice)
	{
		super.OnUpdate(timeSlice);
		if (!m_bIsLocalPlayerController || !GetControlledEntity())
			return;
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(GetControlledEntity().FindComponent(SCR_CompartmentAccessComponent));
		if (access)
			access.MP_ApplySpawnCamera();
	}
}
