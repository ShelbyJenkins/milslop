// Run-MS_BurnIn-Visuals gives the client -msBurnInCamera, which replaces its view
// with this camera above the active arena's centre.
class MS_BurnInCameraClass : SCR_CameraBaseClass {}

class MS_BurnInCamera : SCR_CameraBase
{
	protected static const float HEIGHT_M = 25;
	protected static const float PITCH_DEG = -10;
	protected RV_PlayZoneComponent m_Zone;
	protected int m_iTurnSeconds;
	protected vector m_vCentre;
	protected vector m_vPosition;

	static void Start(notnull IEntity gameMode)
	{
		Resource settings = Resource.Load("{E26A758D55A4465C}Prefabs/Testing/MS_BurnInSettings.et");
		int turnSeconds;
		if (!settings.IsValid() || !settings.GetResource().ToBaseContainer().Get("m_iCameraTurnSeconds", turnSeconds) || turnSeconds < 1)
		{
			Print("MS_BURNIN_CAMERA event=failed reason=MS_BurnInSettings has no camera turn time", LogLevel.ERROR);
			return;
		}
		MS_BurnInCamera camera = MS_BurnInCamera.Cast(GetGame().SpawnEntity(MS_BurnInCamera, gameMode.GetWorld()));
		camera.m_Zone = RV_PlayZoneComponent.Cast(gameMode.FindComponent(RV_PlayZoneComponent));
		camera.m_iTurnSeconds = turnSeconds;
		camera.SetEventMask(EntityEvent.FRAME);
		camera.SetFlags(EntityFlags.ACTIVE, false);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		RV_ZoneShape arena;
		if (m_Zone)
			arena = m_Zone.GetRulesBoundaryShape();
		if (arena && vector.DistanceXZ(arena.GetCentre(), m_vCentre) > 1)
			Place(arena.GetCentre());
		if (m_vPosition == vector.Zero)
			return;
		// Death, spectating and respawn can select another camera.
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras.CurrentCamera() != this)
			cameras.SetCamera(this);
		// The heading follows the server clock, so a slowdown's server_s gives the direction faced.
		float yaw = 360 * Math.Repeat(MS_DeploymentStateComponent.GetSynchronizedTimeSeconds(), m_iTurnSeconds) / m_iTurnSeconds;
		vector transform[4];
		Math3D.AnglesToMatrix(Vector(yaw, PITCH_DEG, 0), transform);
		transform[3] = m_vPosition;
		SetWorldTransform(transform);
	}

	// Above the highest surface at the centre, whether terrain, sea, roof, canopy or deck.
	protected void Place(vector centre)
	{
		m_vCentre = centre;
		BaseWorld world = GetWorld();
		vector top = Vector(centre[0], Math.Max(world.GetSurfaceY(centre[0], centre[2]), 0) + 150, centre[2]);
		m_vPosition = Vector(centre[0], SCR_TerrainHelper.GetTerrainY(top, world, true, new TraceParam()) + HEIGHT_M, centre[2]);
		SetVerticalFOV(GetGame().GetCameraManager().GetFirstPersonFOV());
		SetFarPlane(GetGame().GetViewDistance());
		PrintFormat("MS_BURNIN_CAMERA event=placed position=%1 turn_s=%2", m_vPosition, m_iTurnSeconds);
	}
}

modded class MS_HostComponent
{
	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (System.IsCLIParam("msBurnInCamera"))
			MS_BurnInCamera.Start(GetOwner());
	}
}
