//! A rider on a car's shootin' seat reaches the empty driver seat's prompt by looking at that seat.
modded class SCR_InteractionHandlerComponent
{
	protected UserActionContext m_MS_DriverContext;

	override array<IEntity> GetManualOverrideList(IEntity owner, out vector referencePoint)
	{
		array<IEntity> entities = super.GetManualOverrideList(owner, referencePoint);
		// The stock point one meter ahead of the camera can select the handbrake from a rear seat.
		if (m_MS_DriverContext) referencePoint = m_MS_DriverContext.GetOrigin();
		return entities;
	}

	override protected void HandleOverride(notnull ChimeraCharacter character)
	{
		m_MS_DriverContext = null;
		super.HandleOverride(character);
		if (GetManualCollectionOverride()) return;
		Vehicle car = Vehicle.Cast(character.GetParent());
		if (!car) return;
		STS_Seat seat = STS_VehicleComponent.GetSeatOf(character);
		if (!seat || !seat.GetCompartment() || car.GetPilot()) return;

		BaseActionsManagerComponent actions = BaseActionsManagerComponent.Cast(car.FindComponent(BaseActionsManagerComponent));
		if (!actions) return;
		UserActionContext driver = actions.GetContext("driver");
		CameraBase camera = GetGame().GetCameraManager().CurrentCamera();
		if (!driver || !camera) return;
		vector target = driver.GetOrigin();
		float range = driver.GetVisibilityRange(GetVisibilityRange());
		if (vector.DistanceSq(character.GetOrigin(), target) > range * range) return;
		vector forward = camera.GetWorldTransformAxis(2);
		float radius = driver.GetRadius();
		if (!MS_LooksAtSeat(camera.GetOrigin(), forward, target, radius))
		{
			if (!character.GetCharacterController().IsInThirdPersonView() || !MS_LooksAtSeat(character.EyePosition(), forward, target, radius)) return;
		}

		m_MS_DriverContext = driver;
		m_aCollectedEntities.Insert(car);
		SetManualCollectionOverride(true);
	}

	protected bool MS_LooksAtSeat(vector eye, vector forward, vector target, float radius)
	{
		vector end = eye + forward * vector.Distance(eye, target);
		return Math3D.PointLineSegmentDistanceSqr(target, eye, end) <= radius * radius;
	}
}
