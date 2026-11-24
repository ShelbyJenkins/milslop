[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer/Testing", description: "Drive a placed CBM boat through signed throttle and turning tests, cycling camera views every ten seconds.")]
class CBM_BoatEffectsTestComponentClass : ScriptComponentClass {}

//! One showcase camera. Level stations hold a steady horizon: right, up from sea level, forward from
//! the boat origin along its heading. Attached stations ride the hull in its own model space.
[BaseContainerProps()]
class CBM_EffectsCameraStation
{
	[Attribute("view", UIWidgets.EditBox, "Name used in the capture file.")]
	string m_sName;
	[Attribute("0 40 -200", UIWidgets.EditBox, "Camera position: right, up, forward.")]
	vector m_vEye;
	[Attribute("0 0 -120", UIWidgets.EditBox, "Point the camera looks at, in the same frame.")]
	vector m_vTarget;
	[Attribute("50", UIWidgets.EditBox, "Vertical field of view in degrees.", params: "5 120")]
	float m_fFov;
	[Attribute("0", UIWidgets.CheckBox, "Ride the hull with its pitch and roll, in model space, like a player aboard.")]
	bool m_bAttached;
	[Attribute("1", UIWidgets.CheckBox, "Show this station in the showcase.")]
	bool m_bEnabled;
	[Attribute("0", UIWidgets.CheckBox, "Show this station alone, enabled or not. More than one soloed station stops the game loading.")]
	bool m_bSolo;
}

//! Place this prefab beside an unoccupied CBM boat in a local Workbench test world.
class CBM_BoatEffectsTestComponent : ScriptComponent
{
	[Attribute("CBM_Boat", UIWidgets.EditBox, "Name of the placed boat.")]
	protected string m_sBoatName;

	[Attribute("0.5", UIWidgets.Slider, "Throttle held during Play. Set before Play: -1 is full astern, 0 idle, 1 full ahead.", params: "-1 1 0.01")]
	protected float m_fThrottle;
	[Attribute("0", UIWidgets.Slider, "Rudder held in manual mode and the showcase.", params: "-1 1 0.01")]
	protected float m_fRudder;

	[Attribute("0", UIWidgets.CheckBox, "Cycle ahead, port/starboard turns, astern and astern turns, then idle. Each leg lasts 45 seconds.")]
	protected bool m_bCycleManeuvers;
	[Attribute("0", UIWidgets.CheckBox, "Save each camera view to the profile CBM_BoatEffects folder.")]
	protected bool m_bCapture;
	[Attribute("0", UIWidgets.CheckBox, "Foam inspection: 60 seconds ahead, 60 astern, then coast. Only the hull foam mat is enabled.")]
	protected bool m_bInspectFoam;
	[Attribute("0", UIWidgets.CheckBox, "Run foam validation without screenshots or camera changes: ahead, astern, coast, then disabled. Writes CBM_FOAM telemetry every 0.25 seconds.")]
	protected bool m_bValidateFoam;
	[Attribute("0", UIWidgets.EditBox, "Camera-free hull validation: 0 off, 1 mist only, 2 wake only. Six driving legs, coast, disabled; no screenshots.", params: "0 2 1")]
	protected int m_iValidateHull;
	protected bool m_bOriginalMist;
	protected bool m_bOriginalWake;
	[Attribute("20", UIWidgets.EditBox, "Requested validation speed in knots. Reports actual speed; unattainable speeds are not silently accepted.", params: "0.1 inf")]
	protected float m_fValidationTargetKnots;
	[Attribute("5", UIWidgets.EditBox, "Requested astern validation speed in knots. Set from the vessel's supported reverse speed.", params: "0.1 inf")]
	protected float m_fValidationAsternKnots;
	[Attribute("180", UIWidgets.EditBox, "Seconds per powered validation leg. Must include acceleration and at least two full foam lifetimes at steady speed.", params: "30 inf")]
	protected float m_fValidationLegSeconds;
	protected float m_fValidationSample;
	protected float m_fValidationThrottle;
	protected int m_iValidationStage = -1;
	protected float m_fValidationDrainSeconds = 30;
	[Attribute("1", UIWidgets.CheckBox, "Enable the independent hull foam mat.")]
	protected bool m_bFoamMat;
	protected bool m_bOriginalFoam;

	[Attribute("0", UIWidgets.CheckBox, "Enable shared hull mist, waves and foam during this test.")]
	protected bool m_bHullEffects;
	[Attribute("0", UIWidgets.EditBox, "Motor index to frame on multi-motor boats.", params: "0 inf")]
	protected int m_iMotorIndex;
	protected CBM_HullWaterEffectsComponent m_HullEffects;
	protected bool m_bOriginalHullEffects;
	protected ref array<CBM_PropWashComponent> m_aWash = {};
	//! The hull's thrust effect switches as the boat ships them: one set for every motor.
	protected bool m_bOriginalThrust;
	protected bool m_bOriginalSwirl;
	protected int m_iShot;
	protected bool m_bViewCaptured;
	protected IEntity m_Boat;
	protected CBM_HelmComponent m_Helm;
	protected SCR_CameraBase m_Camera;
	protected CameraBase m_PreviousCamera;
	protected bool m_bHadInfiniteFuel;
	protected bool m_bStarted;
	protected float m_fElapsed;
	protected float m_fViewTime;
	protected float m_fStartRetry;
	[Attribute("0", UIWidgets.EditBox, "Initial camera view: 0-7 exterior, 8 overhead, 9 prop side, 10 prop rear quarter, 11 below shaft, 12 prop close-up, 13 surface prop quarter, 14 surface prop overhead.")]
	protected int m_iView;

	[Attribute("0", UIWidgets.CheckBox, "Showcase: hold Showcase Knots ahead with the boat's own effect settings and cycle the showcase stations.", category: "Showcase")]
	protected bool m_bShowcase;
	[Attribute("20", UIWidgets.EditBox, "Speed held during the showcase, in knots; negative holds it astern. -cbmShowcaseKnots=<knots> overrides it.", params: "-30 60", category: "Showcase")]
	protected float m_fShowcaseKnots;
	[Attribute("40", UIWidgets.EditBox, "Seconds of driving before the first station, so the wake builds up. -cbmShowcaseSettle=<seconds> overrides it.", params: "0 600", category: "Showcase")]
	protected float m_fShowcaseSettleSeconds;
	[Attribute("6", UIWidgets.EditBox, "Seconds per station. A capture is taken one second before the cut.", params: "2 120", category: "Showcase")]
	protected float m_fShowcaseStationSeconds;
	[Attribute("1", UIWidgets.CheckBox, "Keep cycling the stations; off ends Play's showcase after one pass.", category: "Showcase")]
	protected bool m_bShowcaseLoop;
	[Attribute("", UIWidgets.Object, "Showcase cameras, in order. The enabled ones play, or a soloed one alone; more than one soloed stops the game loading.", category: "Showcase")]
	protected ref array<ref CBM_EffectsCameraStation> m_aShowcaseStations;
	protected int m_iStation = -1;
	protected bool m_bStationCaptured;
	protected int m_iStationFrames;
	protected int m_iStationStartTick;
	protected string m_sShowcaseRun = "showcase";
	protected vector m_vForward;
	protected vector m_vRight;

	[Attribute("", UIWidgets.EditBox, "Bench: effect configurations every showcase station is timed in, comma separated: ship (as the boat ships), off, nohull, noprop. Each switch settles, then frame, render, GPU and simulation times are logged as CBM_BENCH. -cbmBench=<list> sets it.", category: "Bench")]
	protected string m_sBenchConfigs;
	[Attribute("6", UIWidgets.EditBox, "Bench: seconds after each switch before measuring, so effects fill or drain. -cbmBenchSettle=<seconds> sets it.", params: "0 600", category: "Bench")]
	protected float m_fBenchSettleSeconds;
	[Attribute("6", UIWidgets.EditBox, "Bench: seconds measured in each configuration. -cbmBenchMeasure=<seconds> sets it.", params: "1 600", category: "Bench")]
	protected float m_fBenchMeasureSeconds;
	protected ref array<string> m_aBenchConfigs = {};
	protected int m_iBenchWindow = -1;
	protected bool m_bBenchSwitch;
	protected bool m_bBenchMeasuring;
	protected float m_fBenchClock;
	protected int m_iBenchFrames;
	protected int m_iBenchStartTick;
	protected float m_fBenchFrameMs;
	protected float m_fBenchRenderMs;
	protected float m_fBenchGpuMs;
	protected float m_fBenchSimulationMs;
	protected ref array<float> m_aBenchFrameMs = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		// Two soloed stations cannot both play alone, so the game stops loading rather than guess.
		string soloed;
		int solos;
		if (m_aShowcaseStations)
		{
			foreach (CBM_EffectsCameraStation solo : m_aShowcaseStations)
			{
				if (!solo.m_bSolo)
					continue;
				if (solos > 0)
					soloed += ", ";
				soloed += solo.m_sName;
				solos++;
			}
		}
		if (solos > 1)
		{
			Print(string.Format("CBM effects test: %1 showcase stations are soloed (%2). Solo one at most; the game will not load.", solos, soloed), LogLevel.FATAL);
			GetGame().RequestClose();
			return;
		}
		if (Replication.IsClient() || System.IsConsoleApp())
			return;
		// Explicit validation overrides never enter the camera inspection path.
		string validationMode;
		if (System.GetCLIParam("cbmHullMode", validationMode))
		{
			int mode = validationMode.ToInt();
			if (mode == 1 || mode == 2) m_iValidateHull = mode;
		}
		string validationLeg;
		if (m_iValidateHull > 0 && System.GetCLIParam("cbmHullLegSeconds", validationLeg))
			m_fValidationLegSeconds = Math.Max(30, validationLeg.ToFloat());
		// -cbmShowcaseRun=<name> captures one pass of the showcase stations under that name.
		string showcaseRun;
		if (System.GetCLIParam("cbmShowcaseRun", showcaseRun) && !showcaseRun.IsEmpty())
		{
			m_bShowcase = true;
			m_bCapture = true;
			m_bShowcaseLoop = false;
			m_sShowcaseRun = showcaseRun;
			m_iValidateHull = 0;
			m_bValidateFoam = false;
		}
		string showcaseKnots;
		if (System.GetCLIParam("cbmShowcaseKnots", showcaseKnots) && !showcaseKnots.IsEmpty())
			m_fShowcaseKnots = showcaseKnots.ToFloat();
		string showcaseSettle;
		if (System.GetCLIParam("cbmShowcaseSettle", showcaseSettle) && !showcaseSettle.IsEmpty())
			m_fShowcaseSettleSeconds = showcaseSettle.ToFloat();
		// A soloed station plays alone, otherwise the enabled ones do. -cbmShowcaseOnly=<prefix,prefix>
		// instead keeps the stations whose names start with one of them, whatever their switches.
		string showcaseOnly;
		array<string> prefixes = {};
		if (System.GetCLIParam("cbmShowcaseOnly", showcaseOnly) && !showcaseOnly.IsEmpty())
			showcaseOnly.Split(",", prefixes, true);
		if (m_aShowcaseStations)
		{
			array<ref CBM_EffectsCameraStation> kept = {};
			foreach (CBM_EffectsCameraStation station : m_aShowcaseStations)
			{
				bool plays = station.m_bSolo || (solos == 0 && station.m_bEnabled);
				if (!prefixes.IsEmpty())
				{
					plays = false;
					foreach (string prefix : prefixes)
					{
						if (station.m_sName.StartsWith(prefix))
						{
							plays = true;
							break;
						}
					}
				}
				if (plays)
					kept.Insert(station);
			}
			m_aShowcaseStations = kept;
		}
		// -cbmBench=<config,config> times every station in each listed effect configuration.
		string bench;
		if (System.GetCLIParam("cbmBench", bench) && !bench.IsEmpty())
			m_sBenchConfigs = bench;
		string benchSettle;
		if (System.GetCLIParam("cbmBenchSettle", benchSettle) && !benchSettle.IsEmpty())
			m_fBenchSettleSeconds = benchSettle.ToFloat();
		string benchMeasure;
		if (System.GetCLIParam("cbmBenchMeasure", benchMeasure) && !benchMeasure.IsEmpty())
			m_fBenchMeasureSeconds = benchMeasure.ToFloat();
		if (!m_sBenchConfigs.IsEmpty())
		{
			m_sBenchConfigs.Split(",", m_aBenchConfigs, true);
			m_bShowcase = true;
			m_bShowcaseLoop = false;
			m_iValidateHull = 0;
			m_bValidateFoam = false;
		}

		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		m_fElapsed += timeSlice;
		if (!m_bStarted)
		{
			if (m_fElapsed < 1)
				return;
			if (!Start(owner))
			{
				Print("CBM effects test: Boat Name must identify a placed CBM boat with a helm.", LogLevel.ERROR);
				ClearEventMask(owner, EntityEvent.FRAME);
				return;
			}
		}

		if (m_iValidateHull > 0)
		{
			ValidateHull(timeSlice);
			return;
		}
		if (m_bValidateFoam)
		{
			ValidateFoam(timeSlice);
			return;
		}
		if (m_bShowcase)
		{
			Showcase(timeSlice);
			return;
		}
		m_fStartRetry -= timeSlice;
		if (m_fStartRetry <= 0)
		{
			m_Helm.StartEngine();
			m_fStartRetry = 1;
		}
		float throttle = Math.Clamp(m_fThrottle, -1, 1);
		float rudder = Math.Clamp(m_fRudder, -1, 1);
		if (m_bCycleManeuvers)
		{
			int leg = Math.Floor(m_fElapsed / 45);
			leg = leg % 7;
			throttle = 0.6;
			if (leg >= 3)
				throttle = -0.6;
			if (leg == 1 || leg == 4)
				rudder = -0.7;
			if (leg == 2 || leg == 5)
				rudder = 0.7;
			if (leg == 6)
				throttle = 0;
		}
		if (m_bInspectFoam)
		{
			int foamStage = Math.Floor(m_fElapsed / 60);
			throttle = 0.6;
			if (foamStage == 1)
				throttle = -0.6;
			else if (foamStage >= 2)
			{
				throttle = 0;
				rudder = 0;
			}
		}
		m_Helm.SetThrottle(throttle);
		m_Helm.SetRudder(rudder);

		// The built-in debug camera (Ctrl+Alt+C) owns the view until it is closed.
		if (SCR_DebugCameraCore.GetCameraInstance())
			return;

		m_fViewTime += timeSlice;
		if (m_bCapture && !m_bViewCaptured && m_fViewTime >= 8)
		{
			m_bViewCaptured = true;
			FileIO.MakeDirectory("$profile:CBM_BoatEffects");
			System.MakeScreenshot(string.Format("$profile:CBM_BoatEffects/view_%1", m_iShot++));
			PrintFormat("CBM effects capture=%1 elapsed=%2 throttle=%3 rudder=%4 speed=%5", m_iShot - 1, m_fElapsed, throttle, rudder, vector.Dot(m_Boat.GetPhysics().GetVelocity(), m_Boat.GetTransformAxis(2)));
			PrintFormat("CBM inspection view=%1", m_iView);
			CBM_HullWaterEffectsComponent hullEffects = CBM_HullWaterEffectsComponent.Cast(m_Boat.FindComponent(CBM_HullWaterEffectsComponent));
			if (hullEffects)
				PrintFormat("CBM effects foam=%1", hullEffects.DescribeFoam());
			foreach (CBM_OutboardComponent motor : m_Helm.GetOutboards())
			{
				CBM_PropWashComponent wash = CBM_PropWashComponent.Cast(motor.GetOwner().FindComponent(CBM_PropWashComponent));
				if (wash)
					PrintFormat("CBM effects motor_particles=%1 %2", wash.GetParticleCount(), wash.DescribeEffects());
			}
		}
		if (m_fViewTime >= 10)
		{
			if (m_bInspectFoam)
				m_iView = 15 + (m_iView - 15 + 1) % 3;
			else
				m_iView = (m_iView + 1) % 15;
			m_fViewTime = 0;
			m_bViewCaptured = false;
		}
		PlaceCamera();
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras.CurrentCamera() != m_Camera)
			cameras.SetCamera(m_Camera);
	}

	protected bool Start(IEntity owner)
	{
		m_Boat = owner.GetWorld().FindEntityByName(m_sBoatName);
		if (!m_Boat)
			return false;
		m_Helm = CBM_HelmComponent.Cast(m_Boat.FindComponent(CBM_HelmComponent));
		if (!m_Helm)
			return false;

		m_HullEffects = CBM_HullWaterEffectsComponent.Cast(m_Boat.FindComponent(CBM_HullWaterEffectsComponent));
		if ((m_bValidateFoam || m_iValidateHull > 0) && !m_HullEffects) return false;
		if (m_HullEffects)
		{
			m_bOriginalHullEffects = m_HullEffects.AreEffectsEnabled();
			m_bOriginalMist = m_HullEffects.IsMistEnabled();
			m_bOriginalWake = m_HullEffects.IsWakeEnabled();
			m_bOriginalFoam = m_HullEffects.IsFoamEnabled();
			m_bOriginalThrust = m_HullEffects.IsThrustEffectEnabled();
			m_bOriginalSwirl = m_HullEffects.IsSwirlEnabled();
		}
		// The showcase shows the boat exactly as it ships: no effect switches are touched.
		if (m_HullEffects && !m_bShowcase)
		{
			m_HullEffects.SetEffectsEnabled(m_bHullEffects && !m_bInspectFoam && !m_bValidateFoam);
			m_HullEffects.SetFoamEnabled(m_bFoamMat);
			if (m_bValidateFoam) m_HullEffects.SetFoamEnabled(true);
			if (m_iValidateHull > 0)
			{
				m_HullEffects.SetFoamEnabled(false);
				m_HullEffects.SetHullLayers(m_iValidateHull == 1, m_iValidateHull == 2);
				m_HullEffects.SetEffectsEnabled(true);
			}
		}
		foreach (CBM_OutboardComponent motor : m_Helm.GetOutboards())
		{
			CBM_PropWashComponent wash = CBM_PropWashComponent.Cast(motor.GetOwner().FindComponent(CBM_PropWashComponent));
			if (wash)
				m_aWash.Insert(wash);
		}
		// Foam inspection and validation look at their own layers, without the V and swirl.
		if (m_HullEffects && !m_bShowcase)
		{
			bool props = !m_bInspectFoam && !m_bValidateFoam && m_iValidateHull == 0;
			m_HullEffects.SetThrustLayers(m_bOriginalThrust && props, m_bOriginalSwirl && props);
		}
		if (m_bValidateFoam || m_iValidateHull > 0)
		{
			m_bHadInfiniteFuel = m_Helm.IsInfiniteFuelEnabled();
			m_Helm.SetInfiniteFuelEnabled(true);
			m_HullEffects.SetThrustLayers(false, false);
			m_bStarted = true;
			if (m_iValidateHull > 0) PrintFormat("CBM_HULL_BEGIN boat=%1 mode=%2", m_sBoatName, m_iValidateHull);
			else PrintFormat("CBM_FOAM_BEGIN boat=%1", m_sBoatName);
			return true;
		}
		m_iView = Math.Clamp(m_iView, 0, 14);
		if (m_bInspectFoam)
			m_iView = 15;
		vector boat[4];
		m_Boat.GetWorldTransform(boat);
		m_vForward = Vector(boat[2][0], 0, boat[2][2]).Normalized();
		m_vRight = Vector(boat[0][0], 0, boat[0][2]).Normalized();
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Camera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, owner.GetWorld(), params));
		if (!m_Camera)
			return false;

		m_Camera.SetFOVDegree(50);
		m_Camera.SetFarPlane(5000);
		m_PreviousCamera = GetGame().GetCameraManager().CurrentCamera();
		m_bHadInfiniteFuel = m_Helm.IsInfiniteFuelEnabled();
		m_Helm.SetInfiniteFuelEnabled(true);
		m_bStarted = true;
		PlaceCamera();
		GetGame().GetCameraManager().SetCamera(m_Camera);
		return true;
	}

	//! Hold the showcase speed ahead and cycle the stations. Captures land in
	//! $profile:CBM_BoatEffects/<run>/ one second before each cut.
	protected void Showcase(float timeSlice)
	{
		m_fStartRetry -= timeSlice;
		if (m_fStartRetry <= 0)
		{
			m_Helm.StartEngine();
			m_fStartRetry = 1;
		}
		float speed = vector.Dot(m_Boat.GetPhysics().GetVelocity(), m_Boat.GetTransformAxis(2));
		// Negative knots hold that speed astern.
		float direction = 1;
		if (m_fShowcaseKnots < 0)
			direction = -1;
		float target = Math.AbsFloat(m_fShowcaseKnots) * 1852 / 3600;
		// Proportional and integral, so a quick boat holds its speed instead of hunting round it.
		float error = target - speed * direction;
		m_fValidationThrottle = Math.Clamp(m_fValidationThrottle + error * timeSlice * 0.03, 0, 1);
		m_Helm.SetThrottle(direction * Math.Clamp(m_fValidationThrottle + error * 0.15, 0, 1));
		m_Helm.SetRudder(Math.Clamp(m_fRudder, -1, 1));

		// The built-in debug camera (Ctrl+Alt+C) owns the view until it is closed.
		if (SCR_DebugCameraCore.GetCameraInstance() || !m_aShowcaseStations || m_aShowcaseStations.IsEmpty())
			return;
		if (!m_aBenchConfigs.IsEmpty())
		{
			Bench(timeSlice, speed);
			return;
		}

		float elapsed = m_fElapsed - 1;
		float settle = Math.Max(0, m_fShowcaseSettleSeconds);
		float span = Math.Max(2, m_fShowcaseStationSeconds);
		int count = m_aShowcaseStations.Count();
		int pass;
		if (elapsed >= settle)
			pass = Math.Floor((elapsed - settle) / span);
		if (pass >= count && !m_bShowcaseLoop)
		{
			PrintFormat("CBM_SHOWCASE_END run=%1 stations=%2", m_sShowcaseRun, count);
			m_Helm.ReleaseHelm();
			m_Helm.SetInfiniteFuelEnabled(m_bHadInfiniteFuel);
			m_bStarted = false;
			ClearEventMask(GetOwner(), EntityEvent.FRAME);
			return;
		}

		int station = pass % count;
		if (pass != m_iStation)
		{
			m_iStation = pass;
			m_bStationCaptured = false;
			m_iStationFrames = 0;
			m_iStationStartTick = System.GetTickCount();
		}
		m_iStationFrames++;
		CBM_EffectsCameraStation view = m_aShowcaseStations[station];
		PlaceStation(view);
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras.CurrentCamera() != m_Camera)
			cameras.SetCamera(m_Camera);

		if (!m_bCapture || m_bStationCaptured || elapsed < settle || elapsed - settle - pass * span < span - 1)
			return;
		m_bStationCaptured = true;
		string folder = "$profile:CBM_BoatEffects/" + m_sShowcaseRun;
		FileIO.MakeDirectory("$profile:CBM_BoatEffects");
		FileIO.MakeDirectory(folder);
		System.MakeScreenshot(string.Format("%1/%2_%3", folder, station.ToString(2), view.m_sName));
		// Frames a second of wall-clock time since the cut, including it.
		float seconds = Math.Max(0.001, (System.GetTickCount() - m_iStationStartTick) / 1000.0);
		PrintFormat("CBM_SHOWCASE capture=%1 name=%2 elapsed=%3 speed_kn=%4 throttle=%5 fps=%6", station, view.m_sName, elapsed, speed * 3600 / 1852, m_fValidationThrottle, m_iStationFrames / seconds);
		foreach (CBM_PropWashComponent wash : m_aWash)
			PrintFormat("CBM_SHOWCASE prop %1", wash.DescribeEffects());
		if (m_HullEffects)
		{
			PrintFormat("CBM_SHOWCASE foam %1", m_HullEffects.DescribeFoam());
			m_HullEffects.LogHullValidation(elapsed, view.m_sName, 1, m_fRudder);
			m_HullEffects.LogHullValidation(elapsed, view.m_sName, 2, m_fRudder);
		}
	}

	//! Times each station in every bench configuration in turn, the same camera and speed for
	//! all of them: switch, settle, then measure and log CBM_BENCH. A capture of the measured
	//! view lands in the run's folder, and the next switch waits a frame so it stays out of it.
	protected void Bench(float timeSlice, float speed)
	{
		int configs = m_aBenchConfigs.Count();
		int windows = configs * m_aShowcaseStations.Count();
		if (m_iBenchWindow >= windows)
		{
			ApplyBenchConfig("ship");
			PrintFormat("CBM_SHOWCASE_END run=%1 stations=%2 bench=%3", m_sShowcaseRun, m_aShowcaseStations.Count(), m_sBenchConfigs);
			m_Helm.ReleaseHelm();
			m_Helm.SetInfiniteFuelEnabled(m_bHadInfiniteFuel);
			m_bStarted = false;
			ClearEventMask(GetOwner(), EntityEvent.FRAME);
			return;
		}
		int window = Math.Max(m_iBenchWindow, 0);
		CBM_EffectsCameraStation view = m_aShowcaseStations[window / configs];
		PlaceStation(view);
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras.CurrentCamera() != m_Camera)
			cameras.SetCamera(m_Camera);
		string config = m_aBenchConfigs[window % configs];
		// The first configuration plays from the start, through the showcase's settle.
		if (m_iBenchWindow < 0 || m_bBenchSwitch)
		{
			m_iBenchWindow = window;
			m_bBenchSwitch = false;
			m_bBenchMeasuring = false;
			m_fBenchClock = 0;
			ApplyBenchConfig(config);
			return;
		}
		m_fBenchClock += timeSlice;
		float settle = Math.Max(0, m_fBenchSettleSeconds);
		if (m_iBenchWindow == 0)
			settle = Math.Max(settle, m_fShowcaseSettleSeconds);
		if (m_fBenchClock < settle)
			return;
		if (!m_bBenchMeasuring)
		{
			m_bBenchMeasuring = true;
			m_iBenchFrames = 0;
			m_iBenchStartTick = System.GetTickCount();
			m_fBenchFrameMs = 0;
			m_fBenchRenderMs = 0;
			m_fBenchGpuMs = 0;
			m_fBenchSimulationMs = 0;
			m_aBenchFrameMs.Clear();
			return;
		}
		m_iBenchFrames++;
		m_aBenchFrameMs.Insert(timeSlice * 1000);
		ProfileData profile = System.GetProfileData();
		if (profile)
		{
			m_fBenchFrameMs += profile.FrameTimeMs;
			m_fBenchRenderMs += profile.RenderTimeMs;
			m_fBenchGpuMs += profile.GPUTimeMs;
			m_fBenchSimulationMs += profile.SimulationTimeMs;
		}
		if (m_fBenchClock < settle + Math.Max(1, m_fBenchMeasureSeconds))
			return;

		float frames = Math.Max(m_iBenchFrames, 1);
		float wallMs = System.GetTickCount() - m_iBenchStartTick;
		m_aBenchFrameMs.Sort();
		int last = m_aBenchFrameMs.Count() - 1;
		int slowIndex = last * 0.95;
		float median = m_aBenchFrameMs[last / 2];
		float slow = m_aBenchFrameMs[slowIndex];
		string row = string.Format("station=%1 config=%2 window=%3 frames=%4 wall_ms=%5 p50_ms=%6 p95_ms=%7", view.m_sName, config, m_iBenchWindow, m_iBenchFrames, wallMs / frames, median, slow);
		row += string.Format(" frame_ms=%1 render_ms=%2 gpu_ms=%3 sim_ms=%4 speed_kn=%5", m_fBenchFrameMs / frames, m_fBenchRenderMs / frames, m_fBenchGpuMs / frames, m_fBenchSimulationMs / frames, speed * 3600 / 1852);
		Print("CBM_BENCH " + row);
		foreach (CBM_PropWashComponent wash : m_aWash)
			PrintFormat("CBM_BENCH prop %1", wash.DescribeEffects());
		if (m_HullEffects)
			PrintFormat("CBM_BENCH foam %1", m_HullEffects.DescribeFoam());
		if (m_bCapture)
		{
			string folder = "$profile:CBM_BoatEffects/" + m_sShowcaseRun;
			FileIO.MakeDirectory("$profile:CBM_BoatEffects");
			FileIO.MakeDirectory(folder);
			System.MakeScreenshot(string.Format("%1/%2_%3_%4", folder, m_iBenchWindow.ToString(2), view.m_sName, config));
		}
		m_iBenchWindow++;
		m_bBenchSwitch = true;
	}

	//! ship: the boat's own switches. off: every hull and prop layer off. nohull: hull spray, waves
	//! and foam mat off. noprop: the V and swirl off.
	protected void ApplyBenchConfig(string config)
	{
		if (!m_HullEffects)
			return;

		bool hull = config != "off" && config != "nohull";
		bool prop = config != "off" && config != "noprop";
		m_HullEffects.SetEffectsEnabled(hull && m_bOriginalHullEffects);
		m_HullEffects.SetFoamEnabled(hull && m_bOriginalFoam);
		m_HullEffects.SetThrustLayers(prop && m_bOriginalThrust, prop && m_bOriginalSwirl);
	}

	protected void PlaceStation(CBM_EffectsCameraStation station)
	{
		vector eye, target, up;
		if (station.m_bAttached)
		{
			eye = m_Boat.CoordToParent(station.m_vEye);
			target = m_Boat.CoordToParent(station.m_vTarget);
			up = m_Boat.GetTransformAxis(1);
		}
		else
		{
			vector forward = m_Boat.GetTransformAxis(2);
			forward[1] = 0;
			forward.Normalize();
			vector right = m_Boat.GetTransformAxis(0);
			right[1] = 0;
			right.Normalize();
			vector origin = m_Boat.GetOrigin();
			origin[1] = m_Boat.GetWorld().GetOceanBaseHeight();
			eye = origin + right * station.m_vEye[0] + vector.Up * station.m_vEye[1] + forward * station.m_vEye[2];
			target = origin + right * station.m_vTarget[0] + vector.Up * station.m_vTarget[1] + forward * station.m_vTarget[2];
			up = vector.Up;
		}
		vector camera[4];
		Math3D.DirectionAndUpMatrix((target - eye).Normalized(), up, camera);
		camera[3] = eye;
		m_Camera.SetWorldTransform(camera);
		m_Camera.SetFOVDegree(station.m_fFov);
	}

	protected void ValidateFoam(float timeSlice)
	{
		float leg = Math.Max(30, m_fValidationLegSeconds);
		float elapsed = m_fElapsed - 1;
		int stage;
		if (elapsed >= leg) stage = 1;
		if (elapsed >= leg * 2) stage = 2;
		if (stage == 2 && m_iValidationStage < 2)
			m_fValidationDrainSeconds = Math.Max(30, m_HullEffects.GetFoamLifetime() * 2);
		if (elapsed >= leg * 2 + m_fValidationDrainSeconds) stage = 3;
		if (elapsed >= leg * 2 + m_fValidationDrainSeconds * 2)
		{
			Print("CBM_FOAM_END complete=1");
			m_HullEffects.SetFoamEnabled(m_bOriginalFoam);
			m_HullEffects.SetEffectsEnabled(m_bOriginalHullEffects);
			m_HullEffects.SetThrustLayers(m_bOriginalThrust, m_bOriginalSwirl);
			m_Helm.ReleaseHelm();
			m_Helm.SetInfiniteFuelEnabled(m_bHadInfiniteFuel);
			m_bStarted = false;
			ClearEventMask(GetOwner(), EntityEvent.FRAME);
			return;
		}
		if (stage != m_iValidationStage)
		{
			m_fValidationThrottle = 0;
			m_iValidationStage = stage;
		}
		string phase = "ahead";
		float direction = 1;
		float targetKnots = m_fValidationTargetKnots;
		if (stage == 1) { phase = "astern"; direction = -1; }
		if (stage == 1) targetKnots = m_fValidationAsternKnots;
		if (stage == 2) phase = "coast";
		if (stage == 3) phase = "disabled";
		m_HullEffects.SetFoamEnabled(stage < 3);
		float throttle;
		if (stage < 2)
		{
			m_fStartRetry -= timeSlice;
			if (m_fStartRetry <= 0)
			{
				m_Helm.StartEngine();
				m_fStartRetry = 1;
			}
			float speed = vector.Dot(m_Boat.GetPhysics().GetVelocity(), m_Boat.GetTransformAxis(2));
			float error = Math.Max(0.1, targetKnots) * 1852 / 3600 - speed * direction;
			m_fValidationThrottle = Math.Clamp(m_fValidationThrottle + error * timeSlice * 0.08, 0, 1);
			throttle = direction * m_fValidationThrottle;
		}
		m_Helm.SetThrottle(throttle);
		m_Helm.SetRudder(0);
		m_fValidationSample -= timeSlice;
		if (m_fValidationSample <= 0)
		{
			m_fValidationSample = 0.25;
			m_HullEffects.LogFoamValidation(elapsed, phase, targetKnots);
		}
	}

	protected void ValidateHull(float timeSlice)
	{
		float elapsed = m_fElapsed - 1;
		float leg = Math.Max(30, m_fValidationLegSeconds);
		int stage = Math.Floor(elapsed / leg);
		if (elapsed >= leg * 6) stage = 6;
		if (elapsed >= leg * 6 + 15) stage = 7;
		if (elapsed >= leg * 6 + 30)
		{
			Print("CBM_HULL_END complete=1");
			m_HullEffects.SetHullLayers(m_bOriginalMist, m_bOriginalWake);
			m_HullEffects.SetEffectsEnabled(m_bOriginalHullEffects);
			m_HullEffects.SetFoamEnabled(m_bOriginalFoam);
			m_HullEffects.SetThrustLayers(m_bOriginalThrust, m_bOriginalSwirl);
			m_Helm.ReleaseHelm();
			m_Helm.SetInfiniteFuelEnabled(m_bHadInfiniteFuel);
			m_bStarted = false;
			ClearEventMask(GetOwner(), EntityEvent.FRAME);
			return;
		}
		if (stage != m_iValidationStage)
		{
			m_fValidationThrottle = 0;
			m_iValidationStage = stage;
		}
		ref array<string> phases = {"ahead", "ahead_left", "ahead_right", "astern", "astern_left", "astern_right", "coast", "disabled"};
		float rudder, throttle;
		if (stage == 1 || stage == 4) rudder = -0.7;
		if (stage == 2 || stage == 5) rudder = 0.7;
		if (stage < 6)
		{
			float direction = 1;
			float target = m_fValidationTargetKnots;
			if (stage >= 3) { direction = -1; target = m_fValidationAsternKnots; }
			float speed = vector.Dot(m_Boat.GetPhysics().GetVelocity(), m_Boat.GetTransformAxis(2));
			m_fValidationThrottle = Math.Clamp(m_fValidationThrottle + (target * 1852 / 3600 - speed * direction) * timeSlice * 0.08, 0, 1);
			throttle = direction * m_fValidationThrottle;
			m_fStartRetry -= timeSlice;
			if (m_fStartRetry <= 0) { m_Helm.StartEngine(); m_fStartRetry = 1; }
		}
		m_Helm.SetThrottle(throttle);
		m_Helm.SetRudder(rudder);
		m_HullEffects.SetEffectsEnabled(stage != 7);
		m_fValidationSample -= timeSlice;
		if (m_fValidationSample <= 0)
		{
			m_fValidationSample = 0.25;
			m_HullEffects.LogHullValidation(elapsed, phases[stage], m_iValidateHull, rudder);
		}
	}

	protected void PlaceCamera()
	{
		vector boat[4];
		m_Boat.GetWorldTransform(boat);
		m_vForward = Vector(boat[2][0], 0, boat[2][2]).Normalized();
		m_vRight = Vector(boat[0][0], 0, boat[0][2]).Normalized();
		vector mins, maxs;
		m_Boat.GetBounds(mins, maxs);
		vector centre = m_Boat.CoordToParent((mins + maxs) * 0.5);
		float radius = Math.Max(2, (maxs - mins).Length() * 0.5);
		float distance = radius / Math.Sin(25 * Math.DEG2RAD);
		vector position;
		vector up = vector.Up;
		if (m_bInspectFoam && m_HullEffects)
		{
			float signedSpeed = vector.Dot(m_Boat.GetPhysics().GetVelocity(), m_vForward);
			vector trailing = -m_vForward;
			if (signedSpeed < 0) trailing = m_vForward;
			float length = m_HullEffects.GetWaterlineLength();
			float reach = Math.Max(15, Math.Min(100, Math.AbsFloat(signedSpeed) * 10));
			if (m_iView == 15) reach = Math.Max(12, length * 0.25);
			else if (m_iView == 16) reach = Math.Max(25, length * 0.4);
			float frameSize = Math.Max(length * 0.4, reach);
			centre = m_Boat.GetOrigin() + trailing * (length * 0.5 + reach * 0.4);
			centre[1] = m_Boat.GetWorld().GetOceanHeight(centre[0], centre[2]);
			position = centre + vector.Up * frameSize * 1.4;
			up = m_vForward;
			if (m_iView == 16)
			{
				position = centre + m_vRight * frameSize * 0.8 + trailing * frameSize * 0.6 + vector.Up * frameSize * 0.7;
				up = vector.Up;
			}
			else if (m_iView == 17)
				position += vector.Up * frameSize;
		}
		else if (m_iView >= 9 && !m_aWash.IsEmpty())
		{
			CBM_PropWashComponent focus = m_aWash[Math.Clamp(m_iMotorIndex, 0, m_aWash.Count() - 1)];
			float diameter = Math.Max(0.2, focus.GetDiameter());
			centre = focus.GetHubPosition();
			float closeScale = Math.Min(diameter, 0.9);
			// Frame the actual submerged hub, scaled for outboards and large pods.
			if (m_iView >= 13)
			{
				vector jet = focus.GetJetDirection();
				centre += jet * diameter * 4;
				centre[1] = m_Boat.GetWorld().GetOceanHeight(centre[0], centre[2]);
				if (m_iView == 13)
					position = centre + m_vRight * diameter * 12 - jet * diameter * 8 + vector.Up * Math.Max(2, diameter * 7);
				else
				{
					position = centre + vector.Up * Math.Max(4, diameter * 16);
					up = m_vForward;
				}
			}
			else if (m_iView == 9)
				position = centre + m_vRight * closeScale * 9 - m_vForward * closeScale * 2;
			else if (m_iView == 10)
				position = centre - m_vForward * closeScale * 7 + m_vRight * closeScale * 4;
			else if (m_iView == 11)
				position = centre - vector.Up * closeScale * 4 - m_vForward * closeScale * 4;
			else
			{
				centre = centre - vector.Up * diameter * 0.2;
				position = centre + m_vRight * diameter * 3 - m_vForward * diameter;
			}
		}
		else if (m_iView == 8)
		{
			position = centre + vector.Up * distance * 1.8;
			up = m_vForward;
		}
		else
		{
			float angle = m_iView * 45 * Math.DEG2RAD;
			position = centre + (m_vForward * Math.Cos(angle) + m_vRight * Math.Sin(angle)) * distance;
			position[1] = Math.Max(centre[1] + radius * 0.25, m_Boat.GetWorld().GetOceanHeight(position[0], position[2]) + 1.2);
		}

		vector camera[4];
		Math3D.DirectionAndUpMatrix((centre - position).Normalized(), up, camera);
		camera[3] = position;
		m_Camera.SetWorldTransform(camera);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_bStarted)
		{
			if (m_HullEffects)
			{
				m_HullEffects.SetHullLayers(m_bOriginalMist, m_bOriginalWake);
				m_HullEffects.SetEffectsEnabled(m_bOriginalHullEffects);
				m_HullEffects.SetFoamEnabled(m_bOriginalFoam);
				m_HullEffects.SetThrustLayers(m_bOriginalThrust, m_bOriginalSwirl);
			}
			if (m_Helm)
			{
				m_Helm.ReleaseHelm();
				m_Helm.SetInfiniteFuelEnabled(m_bHadInfiniteFuel);
			}
		}
		if (m_Camera)
		{
			CameraManager cameras = GetGame().GetCameraManager();
			if (cameras && cameras.CurrentCamera() == m_Camera)
				cameras.SetCamera(m_PreviousCamera);
			SCR_EntityHelper.DeleteEntityAndChildren(m_Camera);
		}
		super.OnDelete(owner);
	}
}
