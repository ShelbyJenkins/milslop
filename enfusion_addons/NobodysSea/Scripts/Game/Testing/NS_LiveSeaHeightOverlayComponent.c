[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Optional local HUD of offshore passing-wave measurements over three to five minutes. Add NS_WaveMeasurementHUD under the game mode.")]
class NS_LiveSeaHeightOverlayComponentClass : ScriptComponentClass {}

class NS_LiveSeaHeightOverlayComponent : ScriptComponent
{
	protected static const ResourceName LAYOUT = "{04F9C26E75764157}UI/Layouts/Testing/NS_LiveSeaHeightOverlay.layout";

	[Attribute("1", UIWidgets.CheckBox, "Show and sample the wave HUD during Play. Dedicated servers do not run it.", category: "Wave HUD")]
	protected bool m_bEnabled;
	[Attribute("430 0 6900", UIWidgets.Coords, "Southwest corner of the offshore probe grid. All 64 points must be in deep water. The grid covers one simulation patch in world X/Z.", "inf inf purpose=coords space=world", category: "Wave HUD")]
	protected vector m_vProbeOrigin;
	[Attribute("1111", UIWidgets.EditBox, "Fallback OceanPatchSize in metres when the world cannot expose its simulation material. Known bindings use the actual material patch size automatically. Match the material in other worlds; the grid must cover one patch, not repeated ocean copies.", "1 10000 1", category: "Wave HUD")]
	protected float m_fProbeSpan;
	protected float m_fResolvedSpan;

	[Attribute("430 0 6900", UIWidgets.Coords, "World-space start of the offshore wavelength line. Keep the entire line in deep water.", "inf inf purpose=coords space=world", category: "Wave HUD")]
	protected vector m_vWavelengthStart;
	[Attribute("1 0 0", UIWidgets.Coords, "Direction along wave travel, across crests, in world X/Z. Oblique lines measure projected spacing. Y is ignored.", category: "Wave HUD")]
	protected vector m_vWavelengthDirection;
	[Attribute("1500", UIWidgets.Slider, "Wavelength line length in metres; include several complete waves without crossing land.", "20 4000 10", category: "Wave HUD")]
	protected float m_fWavelengthLineLength;
	[Attribute("1", UIWidgets.Slider, "Spatial sample spacing in metres, capped at 2049 points.", "0.25 10 0.25", category: "Wave HUD")]
	protected float m_fWavelengthSampleSpacing;

	[Attribute("1", UIWidgets.Slider, "Scale the top-right panel and text together.", "0.6 1.5 0.1", category: "Wave HUD")]
	protected float m_fPanelScale;
	[Attribute("0", UIWidgets.CheckBox, "Write probe elevations, the latest measured waves and summary CSVs under the profile's NobodysSea/WaveMeasurements directory. Diagnostic capture only; the HUD stays unchanged.", category: "Wave HUD")]
	protected bool m_bLogMeasurements;

	protected ref NS_WaveHudStatistics m_Statistics;
	protected Widget m_Hud;
	protected TextWidget m_Status;
	protected TextWidget m_Footer;
	protected ref array<TextWidget> m_Columns = {};
	protected ref array<ref NS_WaveHudReading> m_Readings = {};
	protected static ref array<int> WINDOWS = {30,60,120,180,300};
	// Each refresh measures a frozen copy a few probes per frame, about one 300 s probe's samples,
	// instead of every window in one long frame.
	protected static const int MEASURE_SAMPLES_PER_FRAME = 3000;
	protected ref array<ref NS_WaveHudMeasurement> m_Pending = {};
	protected ref array<ref NS_WaveHudReading> m_NextReadings = {};
	protected float m_fReadingTime;
	protected float m_fNextSpatialSample;
	protected string m_sSpatialStatus = "Collecting wavelength line";
	protected string m_sHeightText = "-- m";
	protected float m_fNow, m_fNextSample, m_fNextRefresh, m_fSettleUntil;
	protected string m_sQueryStatus = "Waiting for ocean samples";
	protected string m_sLogDirectory;
	protected int m_iLogReset;
	protected bool m_bQueryValid;
#ifdef WORKBENCH
	protected string m_sSavedSimulation, m_sSavedSurface, m_sPendingSimulation, m_sPendingSurface;
	protected int m_iStableReads;
	protected bool m_bSourceBaseline;
#endif

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || System.IsConsoleApp())
		{
			return;
		}
		m_Statistics = new NS_WaveHudStatistics();
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
		ResetMeasurement();
#ifdef WORKBENCH
		GetGame().GetCallqueue().CallLater(PollMaterialSources, 500, true);
#endif
	}

#ifdef WORKBENCH
	// Material Editor saves during Play reach the ocean without an event. Reset once a changed save reads the same twice.
	protected void PollMaterialSources()
	{
		ResourceName simulationName, surfaceName;
		string simulation, surface;
		if (!NS_OceanMaterialBinding.GetWorldSource(GetOwner().GetWorld(), simulationName, surfaceName)
			|| !NS_SeaMaterialSource.Read(simulationName, "OceanSimulation", simulation)
			|| !NS_SeaMaterialSource.Read(surfaceName, "MatOcean", surface))
		{
			m_iStableReads = 0;
			return;
		}
		if (!m_bSourceBaseline)
		{
			m_sSavedSimulation = simulation;
			m_sSavedSurface = surface;
			m_bSourceBaseline = true;
			return;
		}
		if (simulation == m_sSavedSimulation && surface == m_sSavedSurface)
		{
			m_iStableReads = 0;
			return;
		}
		if (simulation == m_sPendingSimulation && surface == m_sPendingSurface)
			m_iStableReads++;
		else
		{
			m_sPendingSimulation = simulation;
			m_sPendingSurface = surface;
			m_iStableReads = 1;
		}
		if (m_iStableReads < 2)
			return;
		m_sSavedSimulation = simulation;
		m_sSavedSurface = surface;
		m_iStableReads = 0;
		ResetMeasurement();
		Print("NS_LIVE_HEIGHT event=material_saved measurement_reset=1", LogLevel.NORMAL);
	}
#endif

	void ResetMeasurement()
	{
		if (!m_Statistics)
		{
			return;
		}
		m_Statistics.Clear();
		m_Readings.Clear();
		m_Pending.Clear();
		m_NextReadings.Clear();
		m_fResolvedSpan = 0;
		m_bQueryValid = false;
		m_sHeightText = "-- m";
		m_fNow = GetOwner().GetWorld().GetWorldTime() * 0.001;
		m_fSettleUntil = m_fNow + 2;
		m_fNextSample = m_fSettleUntil;
		m_fNextSpatialSample = m_fSettleUntil;
		m_sSpatialStatus = "Collecting wavelength line";
		m_fNextRefresh = m_fNow;
		m_sQueryStatus = "Settling after material change";
		m_sLogDirectory = "";
		if (m_bLogMeasurements)
		{
			FileIO.MakeDirectory("$profile:NobodysSea");
			FileIO.MakeDirectory("$profile:NobodysSea/WaveMeasurements");
			m_iLogReset++;
			m_sLogDirectory = "$profile:NobodysSea/WaveMeasurements/" + System.GetUnixTime().ToString() + "-" + m_iLogReset.ToString();
			FileIO.MakeDirectory(m_sLogDirectory);
			PrintFormat("NS_WAVEHUD event=reset time=%1 path=%2 origin=%3 span_m=%4 probes=64", m_fNow, m_sLogDirectory, m_vProbeOrigin, m_fProbeSpan);
			FileHandle samples = FileIO.OpenFile(m_sLogDirectory + "/samples.csv", FileMode.WRITE);
			if (samples)
			{
				string header = "time_s";
				for (int p = 0; p < NS_WaveHudStatistics.PROBES; p++) header += ",probe_" + p.ToString();
				samples.WriteLine(header);
				samples.Close();
			}
			FileHandle summary = FileIO.OpenFile(m_sLogDirectory + "/summary.csv", FileMode.WRITE);
			if (summary)
			{
				summary.WriteLine("time_s,span_s,waves,h13_m,consistency_error,resolution_error,max_gap_s,stable");
				summary.Close();
			}
		}
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bEnabled || !m_Statistics)
		{
			if (m_Hud)
			{
				m_Hud.SetVisible(false);
			}
			return;
		}
		BaseWorld world = owner.GetWorld();
		m_fNow = world.GetWorldTime() * 0.001;
		if (m_fNow >= m_fSettleUntil && m_fNow >= m_fNextSample)
		{
			m_fNextSample = m_fNow + 0.1;
			SampleProbes(world);
		}
		if (m_fNow >= m_fSettleUntil && m_fNow >= m_fNextSpatialSample)
		{
			m_fNextSpatialSample = m_fNow+1;
			SampleLine(world);
		}
		if (m_fNow >= m_fNextRefresh && m_Pending.IsEmpty())
		{
			m_fNextRefresh = m_fNow + 5;
			BeginReading();
		}
		if (!m_Pending.IsEmpty() && StepReading())
		{
			FinishReading();
			Present();
		}
	}

	protected bool ResolveProbeSpan(BaseWorld world)
	{
		m_fResolvedSpan = m_fProbeSpan;
		ResourceName simulation, surface;
		if (NS_OceanMaterialBinding.GetWorldSource(world, simulation, surface))
		{
			Resource resource = Resource.Load(simulation);
			if (resource && resource.IsValid())
			{
				BaseContainer material = resource.GetResource().ToBaseContainer();
				float patch;
				if (material && material.Get("OceanPatchSize",patch)) m_fResolvedSpan = patch;
			}
		}
		if (!NS_WaveHudStatistics.Finite(m_fResolvedSpan) || m_fResolvedSpan <= 0) return false;
		if (m_sLogDirectory != "") PrintFormat("NS_WAVEHUD event=grid origin=%1 span_m=%2 probes=64", m_vProbeOrigin, m_fResolvedSpan);
		return true;
	}

	protected void SampleProbes(BaseWorld world)
	{
		m_bQueryValid = false;
		if (m_fResolvedSpan <= 0 && !ResolveProbeSpan(world))
		{
			m_Statistics.Clear();
			m_sHeightText = "-- m";
			m_sQueryStatus = "Check probe grid extent";
			return;
		}
		array<float> elevations = {};
		if (!NS_WaveHudStatistics.SampleGrid(world, GetGame().GetWorldEntity(), m_vProbeOrigin, m_fResolvedSpan, elevations))
		{
			m_Statistics.Clear();
			m_sHeightText = "-- m";
			m_sQueryStatus = "Move the probe grid offshore";
			return;
		}
		if (!m_Statistics.AddSample(m_fNow, elevations)) return;
		m_bQueryValid = true;
		if (m_sLogDirectory != "")
		{
			FileHandle samples = FileIO.OpenFile(m_sLogDirectory + "/samples.csv", FileMode.APPEND);
			if (samples)
			{
				string line = m_fNow.ToString(-1,9);
				foreach (float value : elevations) line += "," + value.ToString(-1,9);
				samples.WriteLine(line);
				samples.Close();
			}
		}
	}

	protected void SampleLine(BaseWorld world)
	{
		vector direction = m_vWavelengthDirection;
		direction[1] = 0;
		if (!NS_WaveHudStatistics.Finite(direction[0]) || !NS_WaveHudStatistics.Finite(direction[2]) || direction.Length() < 0.001)
		{
			m_Statistics.ClearWavelength();
			m_sSpatialStatus = "Set wavelength direction across crests";
			return;
		}
		direction.Normalize();
		float length = Math.Clamp(m_fWavelengthLineLength,20,4000);
		int intervals = Math.Min(2048,Math.Ceil(length/Math.Clamp(m_fWavelengthSampleSpacing,0.25,10)));
		float spacing = length/intervals;
		GenericWorldEntity ocean = GetGame().GetWorldEntity();
		array<float> elevations = {};
		for (int i = 0; i <= intervals; i++)
		{
			vector point = m_vWavelengthStart+direction*(i*spacing);
			float height = world.GetOceanHeight(point[0],point[2]);
			float base = world.GetOceanBaseHeight();
			if (!ocean || !NS_WaveHudStatistics.Finite(height) || !NS_WaveHudStatistics.Finite(base)
				|| (ocean.GetTerrain(point[0],point[2]) && Math.Min(height,base)-world.GetSurfaceY(point[0],point[2]) < 0.2))
			{
				m_Statistics.ClearWavelength();
				m_sSpatialStatus = "Wavelength line crosses dry/shallow water; move it offshore";
				return;
			}
			elevations.Insert(height-base);
		}
		m_Statistics.AddWavelength(m_fNow,elevations,spacing);
		m_sSpatialStatus = "Wavelength: fixed line along the configured direction";
	}

	protected void BeginReading()
	{
		if (!m_Statistics) return;
		m_fReadingTime = m_fNow;
		NS_WaveHudStatistics frozen = m_Statistics.Freeze();
		foreach (int seconds : WINDOWS)
		{
			string diagnostic;
			if (seconds == 300) diagnostic = m_sLogDirectory;
			m_Pending.Insert(frozen.BeginMeasure(m_fNow,diagnostic,seconds));
		}
	}

	//! Measures probes until this frame's sample budget is spent; true once every window has a reading.
	protected bool StepReading()
	{
		int spent;
		while (m_NextReadings.Count() < m_Pending.Count())
		{
			NS_WaveHudMeasurement measurement = m_Pending[m_NextReadings.Count()];
			if (measurement && !measurement.IsFinished())
			{
				if (spent > 0 && spent+measurement.ProbeSamples() > MEASURE_SAMPLES_PER_FRAME) return false;
				measurement.Step();
				spent += measurement.ProbeSamples();
				continue;
			}
			NS_WaveHudReading reading;
			if (measurement) reading = measurement.Finish();
			m_NextReadings.Insert(reading);
		}
		return true;
	}

	protected void FinishReading()
	{
		m_Readings = m_NextReadings;
		m_NextReadings = new array<ref NS_WaveHudReading>();
		m_Pending.Clear();
		NS_WaveHudReading sample = m_Readings[m_Readings.Count()-1];
		if (!sample || sample.m_Height < 0)
		{
			if (m_bQueryValid) m_sQueryStatus = "Waiting for complete waves";
			m_sHeightText = "-- m";
			return;
		}
		m_sHeightText = NS_WaveHeightPresentation.Height(sample);
		m_sQueryStatus = NS_WaveHeightPresentation.Status(sample);
		if (m_sLogDirectory != "")
		{
			FileHandle summary = FileIO.OpenFile(m_sLogDirectory + "/summary.csv", FileMode.APPEND);
			if (summary)
			{
				summary.WriteLine(string.Format("%1,%2,%3,%4,%5,%6,%7,%8", m_fReadingTime.ToString(-1,9), sample.m_Span, sample.m_Waves, sample.m_Height.ToString(-1,9), sample.m_CheckError, sample.m_ResolutionError, sample.m_MaxGap, sample.m_Stable));
				summary.Close();
			}
			PrintFormat("NS_WAVEHUD event=reading span_s=%1 waves=%2 h13_m=%3 check_error=%4 resolution_error=%5 stable=%6", sample.m_Span, sample.m_Waves, sample.m_Height, sample.m_CheckError, sample.m_ResolutionError, sample.m_Stable);
		}
	}

	string GetWindowReport(int seconds)
	{
		string report = seconds.ToString()+" s";
		int index = WINDOWS.Find(seconds);
		NS_WaveHudReading sample;
		if (index >= 0 && index < m_Readings.Count()) sample = m_Readings[index];
		if (!sample) return report+"\n0.0*\n--\n--\n--\n--\n--\n--\n--\n0";
		report += "\n"+sample.m_Span.ToString(-1,1);
		if (sample.m_Span < seconds-0.2) report += "*";
		if (sample.m_Waves > 0)
			report += string.Format("\n%1\n%2\n%3",sample.m_MeanCrest.ToString(-1,2),sample.m_MeanTrough.ToString(-1,2),sample.m_MeanHeight.ToString(-1,2));
		else report += "\n--\n--\n--";
		if (sample.m_Height >= 0) report += "\n"+sample.m_Height.ToString(-1,2);
		else report += "\n--";
		report += "\n"+sample.m_Hm0.ToString(-1,2);
		float wavelength = m_Statistics.Wavelength(m_fNow,seconds);
		if (wavelength >= 0) report += "\n"+wavelength.ToString(-1,1);
		else report += "\n--";
		if (sample.m_Waves > 0) report += "\n"+sample.m_Period.ToString(-1,2);
		else report += "\n--";
		return report+"\n"+sample.m_Waves.ToString();
	}

	protected void Present()
	{
		if (!m_Hud)
		{
			WorkspaceWidget workspace = GetGame().GetWorkspace();
			if (!workspace)
			{
				return;
			}
			m_Hud = workspace.CreateWidgets(LAYOUT);
			if (!m_Hud)
			{
				return;
			}
			m_Status = TextWidget.Cast(m_Hud.FindAnyWidget("Status"));
			m_Footer = TextWidget.Cast(m_Hud.FindAnyWidget("Footer"));
			array<string> names = {"Window30", "Window60", "Window120", "Window180", "Window300"};
			foreach (string name : names)
			{
				m_Columns.Insert(TextWidget.Cast(m_Hud.FindAnyWidget(name)));
			}
			m_Hud.SetZOrder(1000);
			SizeLayoutWidget panel = SizeLayoutWidget.Cast(m_Hud.FindAnyWidget("PanelSize"));
			float scale = Math.Clamp(m_fPanelScale, 0.6, 1.5);
			if (panel)
			{
				panel.SetWidthOverride(1000 * scale);
				panel.SetHeightOverride(440 * scale);
			}
			if (m_Status)
			{
				m_Status.SetExactFontSize(Math.Round(20 * scale));
			}
			TextWidget labels = TextWidget.Cast(m_Hud.FindAnyWidget("Labels"));
			SizeLayoutWidget body = SizeLayoutWidget.Cast(m_Hud.FindAnyWidget("BodySize"));
			if (body)
			{
				body.SetHeightOverride(280 * scale);
			}
			if (m_Footer)
			{
				m_Footer.SetExactFontSize(Math.Round(16 * scale));
			}
			if (labels)
			{
				labels.SetText("WINDOW\nObserved (s)\nMean crest (m)\nMean trough (m)\nMean wave height (m)\nSignificant H1/3 (m)\nFour-sigma height (m)\nWavelength (m)\nMean passing period (s)\nPassing waves");
				labels.SetExactFontSize(Math.Round(20 * scale));
			}
			foreach (TextWidget column : m_Columns)
			{
				if (column)
				{
					column.SetExactFontSize(Math.Round(20 * scale));
				}
			}
		}
		m_Hud.SetVisible(true);
		if (m_Status)
		{
			m_Status.SetText("OFFSHORE WAVES | H1/3 " + m_sHeightText + " | " + m_sQueryStatus + "\n" + Math.Max(0,m_fNow-m_fSettleUntil).ToString(-1,1) + " s since reset | Saved material changes reset every window");
		}

		for (int i = 0; i < m_Columns.Count(); i++)
		{
			if (m_Columns[i])
			{
				m_Columns[i].SetText(GetWindowReport(WINDOWS[i]));
			}
		}
		if (m_Footer)
		{
			m_Footer.SetText("Crests/troughs: metres relative to sea level | Passing-wave statistics: 64 fixed probes\n" + m_sSpatialStatus + "\n* Filling window; -- needs complete waves. H1/3 is the sea-height tuning value.");
		}
	}

	override void OnDelete(IEntity owner)
	{
#ifdef WORKBENCH
		if (GetGame() && GetGame().GetCallqueue()) GetGame().GetCallqueue().Remove(PollMaterialSources);
#endif
		if (m_Hud)
		{
			m_Hud.RemoveFromHierarchy();
		}
		m_Hud = null;
		m_Status = null;
		m_Footer = null;
		m_Columns.Clear();
		m_Readings.Clear();
		m_Pending.Clear();
		m_NextReadings.Clear();
		super.OnDelete(owner);
	}
}
