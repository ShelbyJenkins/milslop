[EntityEditorProps(category: "GameScripted/Mil Slop/Race", description: "Automatic race view looking down over the finish toward the checkpoint before it.")]
class MS_RaceFinishCameraClass : MS_SpectatorCameraClass {}

class MS_RaceFinishCamera : MS_SpectatorCamera
{
	static const string CAMERA_NAME = "MS_RaceFinishCamera";

	[Attribute("60", UIWidgets.EditBox, "Height above the finish. With MilSlop's Finish Camera Angle at -1, the camera stands over the finish and aims at the checkpoint before it; otherwise it moves back from the finish to look at it at that angle.", "5 500 1", category: "Spectator Camera")]
	protected float m_fHeight;

	// Set by the authority as each race starts. A named finish point moves with
	// its parent, so peers follow it instead of the finish position.
	[RplProp()] protected string m_sFinishPoint;
	[RplProp()] protected vector m_vFinish;
	[RplProp()] protected vector m_vCheckpoint;
	[RplProp()] protected float m_fAngle;

	void MS_RaceFinishCamera(IEntitySource src, IEntity parent)
	{
		SetEventMask(EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		SetName(CAMERA_NAME);
	}

	void Aim(string finishPoint, vector finish, vector checkpoint, float angle)
	{
		m_sFinishPoint = finishPoint;
		m_vFinish = finish;
		m_vCheckpoint = checkpoint;
		m_fAngle = angle;
		Replication.BumpMe();
	}

	override bool GetView(out vector transform[4])
	{
		BaseWorld world = GetWorld();
		vector focus = m_vFinish;
		MS_RaceFinishPointEntity finish;
		if (!m_sFinishPoint.IsEmpty())
		{
			finish = MS_RaceFinishPointEntity.Cast(world.FindEntityByName(m_sFinishPoint));
			if (!finish) return false;
			focus = finish.GetFinishPosition();
		}
		vector toward = m_vCheckpoint - focus;
		toward[1] = 0;
		if (toward.Length() < 0.001) return false;
		toward.Normalize();
		// Below zero, the camera stands over the finish and aims at the checkpoint.
		float angle = Math.Clamp(m_fAngle, 10, 90);
		float height = Math.Max(m_fHeight, 5);
		vector position = focus;
		if (m_fAngle >= 0) position = focus - toward * (height / Math.Tan(angle * Math.DEG2RAD));
		float ground = Math.Max(world.GetSurfaceY(focus[0], focus[2]), world.GetSurfaceY(position[0], position[2]));
		ground = Math.Max(ground, world.GetOceanBaseHeight());
		if (finish) ground = Math.Max(ground, focus[1]);
		position[1] = ground + height;
		// Angles rather than a look-at, so straight down still faces the checkpoint.
		vector angles = toward.VectorToAngles();
		angles[1] = -angle;
		if (m_fAngle < 0)
		{
			vector checkpoint = m_vCheckpoint;
			checkpoint[1] = Math.Max(world.GetSurfaceY(checkpoint[0], checkpoint[2]), world.GetOceanBaseHeight());
			angles = (checkpoint - position).VectorToAngles();
		}
		Math3D.AnglesToMatrix(angles, transform);
		transform[3] = position;
		return true;
	}

	override IEntity GetStreamingTarget()
	{
		vector transform[4];
		if (GetView(transform)) SetWorldTransform(transform);
		return this;
	}
}
