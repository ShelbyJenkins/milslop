#ifdef WORKBENCH
// A detached snapshot: callers may retain it without observing later mutations.
class NS_SeaHeightCalibrationResult
{
 int m_State;
 bool m_Running, m_Saved, m_Ramping;
 float m_Target, m_Correction, m_Original, m_Height = -1;
 float m_Span, m_CheckError, m_ResolutionError, m_Elapsed;
 int m_Waves, m_Adjustments;
 string m_Message;
}

class NS_SeaHeightCalibration
{
	protected static ref NS_SeaHeightCalibration s_Active;
 protected static ref NS_SeaHeightCalibrationResult s_Result;
 // Invoked once after the helper has been removed; safe to start the next state.
 static ref ScriptInvoker Completed = new ScriptInvoker();
 protected ref NS_WaveHudReading m_Reading;
 protected ref DebugTextScreenSpace m_WavePanel, m_CalibrationPanel;

 static NS_SeaHeightCalibrationResult GetResult()
 {
  if (s_Active) return s_Active.Snapshot(true,false);
  if (!s_Result) return null;
  NS_SeaHeightCalibrationResult copy = new NS_SeaHeightCalibrationResult();
  copy.m_State = s_Result.m_State; copy.m_Running = s_Result.m_Running; copy.m_Saved = s_Result.m_Saved;
  copy.m_Ramping = s_Result.m_Ramping;
  copy.m_Target = s_Result.m_Target; copy.m_Correction = s_Result.m_Correction; copy.m_Original = s_Result.m_Original;
  copy.m_Height = s_Result.m_Height; copy.m_Span = s_Result.m_Span;
  copy.m_CheckError = s_Result.m_CheckError; copy.m_ResolutionError = s_Result.m_ResolutionError;
  copy.m_Elapsed = s_Result.m_Elapsed; copy.m_Waves = s_Result.m_Waves; copy.m_Adjustments = s_Result.m_Adjustments;
  copy.m_Message = s_Result.m_Message;
  return copy;
 }

 protected NS_SeaHeightCalibrationResult Snapshot(bool running, bool saved)
 {
  NS_SeaHeightCalibrationResult result = new NS_SeaHeightCalibrationResult();
  result.m_State = m_Code; result.m_Running = running; result.m_Saved = saved;
  result.m_Ramping = m_Ramping;
  result.m_Target = m_Target; result.m_Correction = m_Correction; result.m_Original = m_Original;
  result.m_Adjustments = m_Adjustments;
  result.m_Elapsed = System.GetTickCount(m_StartTime)*0.001; result.m_Message = s_Status;
  if (m_Reading)
  {
   result.m_Height = m_Reading.m_Height; result.m_Span = m_Reading.m_Span; result.m_Waves = m_Reading.m_Waves;
   result.m_CheckError = m_Reading.m_CheckError; result.m_ResolutionError = m_Reading.m_ResolutionError;
  }
  return result;
 }

 protected void Present()
 {
  string height = NS_WaveHeightPresentation.Height(m_Reading);
  string sample = NS_WaveHeightPresentation.Status(m_Reading);
  if (m_Ramping) { height = "-- m"; sample = "Adjusting correction; fresh sample follows"; }
  string wave = "SEA WAVE HEIGHT\n" + height + "\n" + sample + "\nAverage of the largest third of waves";
  string phase = "Collecting";
  if (m_Ramping) phase = "Adjusting over 10 seconds";
  string panel = string.Format("SEA HEIGHT CALIBRATION\nState %1 | %2\nTarget %3 m\nAccepted band %4 - %5 m\nCorrection %6 | adjustments %7 / 10",m_Code,phase,m_Target.ToString(-1,3),(m_Target*0.9).ToString(-1,3),(m_Target*1.1).ToString(-1,3),m_Correction.ToString(-1,3),m_Adjustments);
  if (m_Reading) panel += string.Format("\nWaves %1 | consistency %2%% | resolution %3%%",m_Reading.m_Waves,(m_Reading.m_CheckError*100).ToString(-1,1),(m_Reading.m_ResolutionError*100).ToString(-1,1));
  panel += "\nStop: Plugins > Nobody's Sea\n       Stop Sea Height Calibration";
  if (!m_WavePanel) m_WavePanel = DebugTextScreenSpace.Create(m_Ocean.GetWorld(),wave,DebugTextFlags.DONT_SCALE,16,16,18,0xFFEBF5FF,0xDD040507);
  else m_WavePanel.SetText(wave);
  if (!m_CalibrationPanel) m_CalibrationPanel = DebugTextScreenSpace.Create(m_Ocean.GetWorld(),panel,DebugTextFlags.DONT_SCALE,16,116,16,0xFFEBF5FF,0xDD040507);
  else m_CalibrationPanel.SetText(panel);
 }

	protected static string s_Status = "No sea-height calibration has run.";
	protected GenericWorldEntity m_Ocean;
	protected NS_SeaHeightCalibrationEntity m_Helper;
	protected ResourceName m_Simulation, m_Surface;
	protected string m_SimulationText, m_SurfaceText;
	protected ref NS_WaveHudStatistics m_Statistics = new NS_WaveHudStatistics();
	protected vector m_Origin;
	protected float m_Patch, m_Original, m_Correction, m_Target;
	protected float m_NextSample, m_NextReading, m_SettleUntil, m_RecordStart, m_NextDisplay;
	protected float m_RampStart, m_RampFrom, m_RampTo, m_PreviousError;
	protected float m_GainScale = 1;
	protected int m_StartTime, m_Code, m_Adjustments;
	protected int m_EarlyDirection, m_EarlyReadings;
	protected bool m_Ramping;

	// WMO bands used by the sea-state tuning tools; the target is a band's upper
	// limit. State 0 has a zero-width band; State 9 has no finite upper limit.
	static float Target(int code)
	{
		array<float> boundaries = {0,0,0.1,0.5,1.25,2.5,4,6,9,14};
		if (code < 1 || code > 8) return -1;
		return boundaries[code+1];
	}

	static bool IsRunning() { return s_Active != null; }
	static string Status() { return s_Status; }

	static bool Start(int code, GenericWorldEntity ocean, ResourceName simulation, ResourceName surface, vector origin, out string reason)
	{
		reason = "Choose State 1-8; only these presets have a positive, bounded height range.";
		float target = Target(code);
		if (target <= 0) return false;
		reason = "Stop the current calibration before starting another.";
		if (s_Active) return false;
		NS_SeaHeightCalibration run = new NS_SeaHeightCalibration();
		run.m_Code = code; run.m_Target = target; run.m_Ocean = ocean;
		run.m_Simulation = simulation; run.m_Surface = surface; run.m_Origin = origin;
		reason = "Save both materials before calibration; their editable source files must be available.";
		if (!NS_SeaMaterialSource.Read(simulation,"OceanSimulation",run.m_SimulationText)
			|| !NS_SeaMaterialSource.Read(surface,"MatOcean",run.m_SurfaceText)) return false;
		Resource resource = Resource.Load(simulation);
		BaseContainer data;
		if (resource && resource.IsValid()) data = resource.GetResource().ToBaseContainer();
		reason = "The simulation needs a positive finite OceanHeightCorrection and OceanPatchSize.";
		if (!data || !data.Get("OceanHeightCorrection",run.m_Original) || !data.Get("OceanPatchSize",run.m_Patch)
			|| !NS_WaveHudStatistics.Finite(run.m_Original) || run.m_Original <= 0
			|| !NS_WaveHudStatistics.Finite(run.m_Patch) || run.m_Patch <= 0) return false;
		run.m_Correction = run.m_Original;
		reason = "Open an ocean world in Edit mode and select an editable layer.";
		WorldEditorAPI api;
		if (ocean) api = ocean._WB_GetEditorAPI();
		if (!api || api.IsGameMode() || !api.BeginEntityAction("Start sea height calibration")) return false;
		IEntitySource helper = api.CreateEntity("NS_SeaHeightCalibrationEntity","NS_SeaHeightCalibration",api.GetCurrentEntityLayerId(),null,vector.Zero,vector.Zero);
		if (helper) run.m_Helper = NS_SeaHeightCalibrationEntity.Cast(api.SourceToEntity(helper));
		api.EndEntityAction();
		if (!run.m_Helper) return false;
		s_Active = run;
		run.m_StartTime = System.GetTickCount();
		run.NewRecord(ocean.GetWorld().GetWorldTime()*0.001);
		run.Report("Started; collecting waves");
		reason = string.Empty;
		return true;
	}

	protected void Report(string message)
	{
		s_Status = string.Format("State %1: %2\nTarget %3 m (+/-10 percent); correction %4",m_Code,message,m_Target.ToString(-1,4),m_Correction.ToString(-1,6));
		Print("NS_CALIBRATION " + s_Status,LogLevel.NORMAL);
  Present();
	}

	protected void NewRecord(float now)
	{
		m_Statistics.Clear();
  m_Reading = null;
		m_EarlyDirection = 0; m_EarlyReadings = 0;
		m_SettleUntil = now+3;
		m_RecordStart = m_SettleUntil;
		m_NextSample = m_SettleUntil;
		m_NextReading = m_SettleUntil+5;
	}

	protected bool Write(float value)
	{
		ref Material material = Material.GetOrLoadMaterial(m_Simulation,0);
		if (!material || !material.SetParam("OceanHeightCorrection",value)) return false;
		m_Correction = value;
		return true;
	}

	protected bool SourcesUnchanged()
	{
		string simulation, surface;
		return NS_SeaMaterialSource.Read(m_Simulation,"OceanSimulation",simulation)
			&& NS_SeaMaterialSource.Read(m_Surface,"MatOcean",surface)
			&& simulation == m_SimulationText && surface == m_SurfaceText;
	}

	static void Stop(string reason = "Cancelled; restored the saved correction", bool removeHelper = true)
	{
		if (!s_Active) return;
		ref NS_SeaHeightCalibration run = s_Active;
		s_Active = null;
		// A material save belongs to its author, even if it interrupts calibration.
		Resource resource = Resource.Load(run.m_Simulation);
		float restore = run.m_Original;
		if (resource && resource.IsValid()) resource.GetResource().ToBaseContainer().Get("OceanHeightCorrection",restore);
		if (!run.Write(restore)) reason += "; reload the material to restore its correction";
		run.Report(reason);
		if (removeHelper) RemoveHelper(run.m_Helper);
  run.m_WavePanel = null; run.m_CalibrationPanel = null;
  s_Result = run.Snapshot(false,false);
  Completed.Invoke(GetResult());
	}

	protected static void RemoveHelper(NS_SeaHeightCalibrationEntity helper) { NS_EditorSeaTransition.RemoveHelper(helper,"Remove sea height calibration"); }

	static void OnUnload(NS_SeaHeightCalibrationEntity helper)
	{
		if (s_Active && s_Active.m_Helper == helper) Stop("World or calibration helper closed",false);
	}

	static void Update(NS_SeaHeightCalibrationEntity helper)
	{
		if (!s_Active || s_Active.m_Helper != helper) { RemoveHelper(helper); return; }
		// Keep the session alive until this callback returns, even when it stops.
		ref NS_SeaHeightCalibration run = s_Active;
		run.Tick();
	}

	protected void Tick()
	{
		WorldEditorAPI api;
		if (m_Ocean) api = m_Ocean._WB_GetEditorAPI();
		IEntitySource source;
		if (api) source = api.EntityToSource(m_Ocean);
		ResourceName simulation, surface;
		if (!source || api.IsGameMode() || !source.Get("OceanSimulation",simulation) || !source.Get("OceanMaterial",surface)
			|| simulation != m_Simulation || surface != m_Surface)
		{ Stop("Ocean assignment changed; calibration stopped"); return; }
		float elapsed = System.GetTickCount(m_StartTime)*0.001;
		float now = m_Ocean.GetWorld().GetWorldTime()*0.001;
  if (now >= m_NextDisplay) { m_NextDisplay = now+0.5; Present(); }
		if (elapsed >= 1800) { Stop("No verified result within 30 minutes; original correction restored"); return; }
		if (m_Ramping)
		{
			float phase = Math.Clamp((now-m_RampStart)/10,0,1);
			if (!Write(Math.Lerp(m_RampFrom,m_RampTo,phase))) { Stop("Could not adjust the ocean material"); return; }
			if (phase >= 1) { m_Ramping = false; NewRecord(now); }
			return;
		}
		if (now < m_SettleUntil) return;
		if (now >= m_NextSample)
		{
			m_NextSample = now+0.1;
			array<float> heights = {};
			if (!NS_WaveHudStatistics.SampleGrid(m_Ocean.GetWorld(),m_Ocean,m_Origin,m_Patch,heights))
			{ Stop("Invalid ocean samples; move the probe grid offshore"); return; }
			m_Statistics.AddSample(now,heights);
		}
		if (now < m_NextReading) return;
		m_NextReading = now+5;
		if (!SourcesUnchanged()) { Stop("A material was edited; calibration stopped without saving"); return; }
		NS_WaveHudReading reading = m_Statistics.Measure(now);
		if (reading && reading.m_Height > 0) Decide(reading,now);
		else { m_EarlyDirection = 0; m_EarlyReadings = 0; }
		if (s_Active == this && !m_Ramping && now-m_RecordStart > 310)
			Stop("No consistent result in five minutes; original correction restored");
	}

	protected void Decide(NS_WaveHudReading reading, float now)
	{
		m_Reading = reading;
  float error = (reading.m_Height-m_Target)/m_Target;
		float magnitude = Math.AbsFloat(error);
		Report(string.Format("Measuring: %1 m, %2 s",reading.m_Height.ToString(-1,4),Math.Round(reading.m_Span)));
		PrintFormat("NS_CALIBRATION reading elapsed_s=%1 span_s=%2 height_m=%3 target_m=%4 correction=%5 check_error=%6 resolution_error=%7 waves=%8 stable=%9",now,reading.m_Span,reading.m_Height,m_Target,m_Correction,reading.m_CheckError,reading.m_ResolutionError,reading.m_Waves,reading.m_Stable);
		// Short records can undercount long waves. Require usable data and three
		// consecutive five-second readings before an asymmetric early correction.
		bool usable = reading.m_Span >= 60 && reading.m_Waves >= 100
			&& reading.m_CheckError <= 0.10 && reading.m_ResolutionError <= 0.05 && reading.m_MaxGap <= 0.25;
		int direction = 0;
		if (usable)
		{
			if (reading.m_Height > m_Target*1.10) direction = -1;
			else if (reading.m_Height < m_Target*0.90*0.50) direction = 1;
		}
		if (direction == 0) m_EarlyReadings = 0;
		else if (direction == m_EarlyDirection) m_EarlyReadings++;
		else m_EarlyReadings = 1;
		m_EarlyDirection = direction;
		bool early = m_EarlyReadings >= 3;
		if (!reading.m_Stable && !early) return;
		if (reading.m_Stable && magnitude <= 0.10)
		{
			Save(reading.m_Height);
			return;
		}
		if (m_Adjustments >= 10) { Stop("Ten corrections did not converge; original correction restored"); return; }
		if (error*m_PreviousError < 0) m_GainScale = Math.Max(0.35,m_GainScale*0.6);
		m_PreviousError = error;
		float gain = 0.6;
		if (magnitude > 0.25) gain = 0.9;
		float factor = Math.Pow(m_Target/reading.m_Height,gain*m_GainScale);
		float minimum = 0.9, maximum = 1.1;
		if (magnitude > 0.25) { minimum = 0.5; maximum = 2; }
		m_RampFrom = m_Correction;
		// Match the material serializer before collecting the verification samples.
		m_RampTo = Math.Round(m_Correction*Math.Clamp(factor,minimum,maximum)*1000)/1000;
		if (m_RampTo <= 0 || m_RampTo == m_Correction)
		{ Stop("Material precision cannot resolve another correction; original restored"); return; }
		if (!NS_WaveHudStatistics.Finite(m_RampTo) || m_RampTo < m_Original/16 || m_RampTo > m_Original*16)
		{ Stop("Required correction exceeded the calibration limit; original restored"); return; }
		m_Adjustments++;
		m_RampStart = now; m_Ramping = true;
		// Discard the old setting immediately; timed sampling resumes after the ramp.
		m_Statistics.Clear(); m_Reading = null;
		m_EarlyDirection = 0; m_EarlyReadings = 0;
		Report("Adjusting correction to " + m_RampTo.ToString(-1,6) + " over 10 seconds");
	}

	protected void Save(float verifiedHeight)
	{
		if (!SourcesUnchanged()) { Stop("Material changed before saving; calibration stopped"); return; }
		Resource resource = Resource.Load(m_Simulation);
		BaseContainer data;
		if (resource && resource.IsValid()) data = resource.GetResource().ToBaseContainer();
		if (!data || !data.Set("OceanHeightCorrection",m_Correction)) { Stop("Could not save the calibrated correction"); return; }
		if (!BaseContainerTools.SaveContainer(data,m_Simulation))
		{
			data.Set("OceanHeightCorrection",m_Original);
			Stop("Saving failed; original correction restored"); return;
		}
		Report(string.Format("Verified %1 m in a stable %2-second sample; saved OceanHeightCorrection",verifiedHeight.ToString(-1,4),Math.Round(m_Reading.m_Span)));
		s_Active = null;
		RemoveHelper(m_Helper);
  m_WavePanel = null; m_CalibrationPanel = null;
  s_Result = Snapshot(false,true);
  Completed.Invoke(GetResult());
	}
}
#endif

[EntityEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Temporary editor driver for automatic sea-height calibration.")]
class NS_SeaHeightCalibrationEntityClass : GenericEntityClass {}
class NS_SeaHeightCalibrationEntity : GenericEntity
{
	void NS_SeaHeightCalibrationEntity(IEntitySource src, IEntity parent) { SetFlags(EntityFlags.EDITOR_ONLY,false); }
#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }
	override void _WB_AfterWorldUpdate(float timeSlice) { NS_SeaHeightCalibration.Update(this); }
	override void _WB_OnDelete(IEntitySource src) { NS_SeaHeightCalibration.OnUnload(this); }
	void ~NS_SeaHeightCalibrationEntity() { NS_SeaHeightCalibration.OnUnload(this); }
#endif
}
