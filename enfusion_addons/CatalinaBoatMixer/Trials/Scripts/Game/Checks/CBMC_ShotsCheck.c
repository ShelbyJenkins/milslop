//! Catalina Boat Mixer - Shots Check
//! ===========================
//!
//! Photographs the boat afloat in the calm, in Workbench Play, which the runner starts through
//! CBMC_PlayOnLoadPlugin, so its float height and trim can be looked at without anyone at the
//! controls. A camera takes one picture from each station: off the port and the starboard side
//! and ahead of the bow, CAMERA_HEIGHT above the water and aimed at the middle of the boat's
//! height above it.
//! Each exterior station's distance is scaled from the boat's bounds so the whole boat
//! fills at most FILL of a view as narrow as MIN_ASPECT at the vertical field of view FOV_DEGREES.
//!
//! Pictures go to $profile:CatalinaBoatMixerChecks/<-cbmcRun>/<station>.png, which the runner
//! copies into its session. Each station is a case that passes when its picture was written.
class CBMC_ShotsCheck : CBMC_Check
{
	static const float FOV_DEGREES = 20;
	static const float MIN_ASPECT = 16.0 / 9.0;
	static const float FILL = 0.85;
	static const float CAMERA_HEIGHT = 1;
	static const float FAR_PLANE = 5000;
	//! Seconds the view settles at a station, while the terrain and the boat stream in, before the picture.
	static const float SETTLE_SECONDS = 2.5;
	//! Seconds after the last picture before the pictures are looked for.
	static const float WRITE_SECONDS = 1;
	static const string DIRECTORY = "$profile:CatalinaBoatMixerChecks";

	protected string m_sRun;
	protected SCR_CameraBase m_Camera;
	protected ref array<string> m_aStations = {"port", "starboard", "bow"};
	protected int m_iStation;
	protected float m_fShotAt = -1;
	protected bool m_bShotTaken;

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		return RequireArgument("cbmcRun", m_sRun);
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		FileIO.MakeDirectory(DIRECTORY);
		FileIO.MakeDirectory(DIRECTORY + "/" + m_sRun);
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Camera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, m_World, params));
		if (!m_Camera)
		{
			Fail("camera_not_spawned");
			return;
		}

		m_Camera.SetFarPlane(FAR_PLANE);
		m_Camera.SetFOVDegree(FOV_DEGREES);
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras.CurrentCamera() != m_Camera)
			cameras.SetCamera(m_Camera);

		if (m_fShotAt < 0)
		{
			PlaceCamera(m_aStations[m_iStation]);
			m_fShotAt = t + SETTLE_SECONDS;
			return;
		}

		if (t < m_fShotAt)
			return;

		if (m_iStation >= m_aStations.Count())
		{
			JudgeShots();
			return;
		}

		// The picture is taken at the end of the frame, so the camera stays where it is for this one.
		if (!m_bShotTaken)
		{
			m_bShotTaken = true;
			System.MakeScreenshot(ShotPath(m_aStations[m_iStation]));
			return;
		}

		m_bShotTaken = false;
		m_iStation++;
		if (m_iStation >= m_aStations.Count())
		{
			m_fShotAt = t + WRITE_SECONDS;
			return;
		}

		PlaceCamera(m_aStations[m_iStation]);
		m_fShotAt = t + SETTLE_SECONDS;
	}

	//------------------------------------------------------------------------------------------------
	protected string ShotPath(string station)
	{
		return DIRECTORY + "/" + m_sRun + "/" + station;
	}

	//------------------------------------------------------------------------------------------------
	protected void PlaceCamera(string station)
	{
		vector mins;
		vector maxs;
		m_Boat.GetBounds(mins, maxs);
		vector boat[4];
		m_Boat.GetTransform(boat);
		vector centre = m_Boat.CoordToParent((mins + maxs) * 0.5);
		float water = m_World.GetOceanHeight(centre[0], centre[2]);
		float aboveWater = centre[1] + (maxs[1] - mins[1]) * 0.5 - water;
		float length = maxs[2] - mins[2];
		float beam = maxs[0] - mins[0];
		float tanUp = Math.Tan(FOV_DEGREES * 0.5 * Math.DEG2RAD) * FILL;
		float tanAcross = Math.Tan(FOV_DEGREES * 0.5 * Math.DEG2RAD) * MIN_ASPECT * FILL;
		vector right = Vector(boat[0][0], 0, boat[0][2]).Normalized();
		vector ahead = Vector(boat[2][0], 0, boat[2][2]).Normalized();
		float fitUp = aboveWater * 0.5 / tanUp;

		vector direction = ahead;
		float distance = length * 0.5 + Math.Max(beam * 0.5 / tanAcross, fitUp);
		if (station != "bow")
		{
			direction = right;
			if (station == "port")
				direction = right * -1;

			distance = beam * 0.5 + Math.Max(length * 0.5 / tanAcross, fitUp);
		}

		vector position = centre + direction * distance;
		position[1] = m_World.GetOceanHeight(position[0], position[2]) + CAMERA_HEIGHT;
		vector aim = centre;
		aim[1] = water + aboveWater * 0.5;
		vector camera[4];
		Math3D.DirectionAndUpMatrix((aim - position).Normalized(), vector.Up, camera);
		camera[3] = position;
		m_Camera.SetWorldTransform(camera);
		Log(string.Format("event=station check=%1 name=%2 camera=%3 distance=%4 length=%5 beam=%6 above_water=%7 boat_angles=%8", m_sName, station, position, distance.ToString(-1, 1), length.ToString(-1, 1), beam.ToString(-1, 1), aboveWater.ToString(-1, 2), m_Boat.GetAngles()));
	}

	protected void PlaceDetailCamera(string station, vector position, vector aim, float fov)
	{
		position = m_Boat.CoordToParent(position);
		aim = m_Boat.CoordToParent(aim);
		vector camera[4];
		Math3D.DirectionAndUpMatrix((aim - position).Normalized(), vector.Up, camera);
		camera[3] = position;
		m_Camera.SetFOVDegree(fov);
		m_Camera.SetWorldTransform(camera);
		Log(string.Format("event=station check=%1 name=%2 camera=%3 aim=%4 boat_heading=%5", m_sName, station, position, aim, m_Boat.GetAngles()[1].ToString(-1, 1)));
	}

	//------------------------------------------------------------------------------------------------
	protected void JudgeShots()
	{
		foreach (string station : m_aStations)
		{
			string path = ShotPath(station) + ".png";
			Case(station, FileIO.FileExists(path), "file=" + path);
		}

		GetGame().GetCameraManager().SetCamera(null);
		SCR_EntityHelper.DeleteEntityAndChildren(m_Camera);
		Finish();
	}
}
