[EntityEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Shows sea transitions, their timing, predicted flashes and progress: for Preview Sea Transition in Edit mode and for the world's sea controller in Play.")]
class NS_SeaTransitionPanelEntityClass : GenericEntityClass {}

//! A viewport text panel. Edit mode reads the templates the preview uses, from the controller prefab.
class NS_SeaTransitionPanelEntity : GenericEntity
{
	protected static const ResourceName CONTROLLER = "{43D3EDF0599D456D}Prefabs/NS_SeaStateController.et";

	[Attribute("1", UIWidgets.CheckBox, "Show the panel in Edit mode and Play. Automated test runs hide it.")]
	protected bool m_bEnabled;

	protected ref DebugTextScreenSpace m_Panel;
	protected ref NS_SeaTransitionStats m_Stats = new NS_SeaTransitionStats();
	// Edit mode: the controller prefab's Flash Height Step, -1 before it is read, and when it was read.
	protected float m_fPrefabFlashHeightStep = -1;
	protected int m_iPrefabReadAt;
	protected ref array<float> m_aPhases = {};

	void NS_SeaTransitionPanelEntity(IEntitySource src, IEntity parent)
	{
		SetEventMask(EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode())
			Draw(false);
	}

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }
	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		if (SCR_Global.IsEditMode())
			Draw(true);
	}
#endif

	protected void Draw(bool editMode)
	{
		if (!m_bEnabled || System.IsConsoleApp() || (!editMode && NS_TestSettings.Get().IsAutomated()))
		{
			m_Panel = null;
			return;
		}
		string text = Describe(editMode);
		if (m_Panel)
			m_Panel.SetText(text);
		else
			m_Panel = DebugTextScreenSpace.Create(GetWorld(), text, DebugTextFlags.DONT_SCALE, 16, 340, 16, 0xFFEBF5FF, 0xDD040507);
	}

	protected string Describe(bool editMode)
	{
		bool running;
		if (editMode)
		{
			ReadPrefab();
#ifdef WORKBENCH
			running = NS_EditorSeaTransition.Describe(m_Stats);
#endif
		}
		else
		{
			NS_SeaStateComponent sea = NS_SeaStateComponent.Find(GetWorld());
			if (!sea)
				return "SEA TRANSITIONS | Play\nThis world has no Nobody's Sea controller.";
			sea.Describe(m_Stats);
			running = true;
		}
		NS_SeaTransitionStats stats = m_Stats;
		string text = "SEA TRANSITIONS | " + stats.m_sSource + " | Flash Height Step " + Metres(stats.m_fFlashHeightStep);
		if (!running)
			text += "\nNo preview: Plugins > Nobody's Sea > Preview Sea Transition";
		else
		{
			if (Replication.IsClient() && !editMode)
				text += "\nHeading for " + stats.m_iTargetCode.ToString() + "; the server runs transitions";
			else if (stats.m_bLiveTuning && !editMode)
				text += "\nLive Material Tuning: Material Editor saves control the ocean";
			else
				text += "\nShowing state " + StateText(stats.m_fState) + ", " + Metres(stats.m_fWaveHeight) + ", heading for " + stats.m_iTargetCode.ToString();
			if (stats.m_fWeatherState >= 0)
				text += "\nWeather's sea: state " + StateText(stats.m_fWeatherState) + ", " + Metres(stats.m_fWeatherWaveHeight) + "; it flashes once " + Metres(stats.m_fFlashHeightStep) + " from the shown sea, or 1 s after the wind holds";
			if (stats.m_Transition)
				text += TransitionText(stats);
			if (editMode)
				text += "\nFlashes in this preview: " + stats.m_iFlashes.ToString();
			else
				text += "\nFlashes since Play: " + stats.m_iFlashes.ToString();
		}
		text += "\nState | wave height | seconds to reach | flashes from the state below";
		foreach (int i, int code : stats.m_aCodes)
		{
			string flashes = "-";
			if (i > 0 && stats.m_aCodes[i - 1] == code - 1 && stats.m_fFlashHeightStep > 0)
				flashes = Flashes(Math.AbsFloat(stats.m_aWaveHeights[i] - stats.m_aWaveHeights[i - 1]), stats.m_fFlashHeightStep).ToString();
			text += "\n" + code.ToString() + " | " + Metres(stats.m_aWaveHeights[i]) + " | " + stats.m_aSeconds[i].ToString(-1, 0) + " s | " + flashes;
		}
		return text;
	}

	//! The running transition: its progress, each leg's seconds and flashes, and the next flash.
	protected string TransitionText(NS_SeaTransitionStats stats)
	{
		NS_SeaStateTransition transition = stats.m_Transition;
		int last = transition.GetPointCount() - 1;
		float phase = 1;
		if (stats.m_fDuration > 0)
			phase = Math.Clamp(stats.m_fElapsed / stats.m_fDuration, 0, 1);
		string text = "\nTransition " + StateText(transition.GetPointState(0)) + " -> " + StateText(transition.GetPointState(last));
		int percent = Math.Round(phase * 100);
		text += ": " + (phase * stats.m_fDuration).ToString(-1, 1) + " of " + stats.m_fDuration.ToString(-1, 1) + " s, " + percent.ToString() + "%";
		transition.FlashPhases(stats.m_fFlashHeightStep, m_aPhases);
		for (int point = 1; point <= last; point++)
		{
			float start = transition.Phase(transition.GetPointState(point - 1));
			float end = transition.Phase(transition.GetPointState(point));
			int legFlashes;
			foreach (float flash : m_aPhases)
			{
				if (flash > start && flash <= end)
					legFlashes++;
			}
			text += "\n   " + StateText(transition.GetPointState(point - 1)) + " -> " + StateText(transition.GetPointState(point)) + ": " + ((end - start) * stats.m_fDuration).ToString(-1, 1) + " s, " + legFlashes.ToString() + " flashes";
			if (phase >= end)
				text += ", done";
			else if (phase > start)
				text += ", now";
		}
		int shown = m_aPhases.Count() - stats.m_iFlashesLeft;
		text += "\nFlashes: " + shown.ToString() + " of " + m_aPhases.Count().ToString() + " shown";
		if (shown < 0 || shown >= m_aPhases.Count())
			return text;
		// A step shows its flash lead after its phase.
		float next = m_aPhases[shown];
		float seconds = Math.Max(0, (next - phase) * stats.m_fDuration + stats.m_fFlashLead);
		return text + "; next in " + seconds.ToString(-1, 1) + " s at state " + StateText(transition.StateAt(next)) + ", " + Metres(transition.WaveHeightAt(next));
	}

	protected void ReadPrefab()
	{
		// Read again each second, so Wave Heights saved to the prefab show.
		if (m_fPrefabFlashHeightStep < 0 || System.GetTickCount(m_iPrefabReadAt) > 1000)
		{
			m_iPrefabReadAt = System.GetTickCount();
			Resource resource = Resource.Load(CONTROLLER);
			IEntityComponentSource controller = SCR_BaseContainerTools.FindComponentSource(resource, "NS_SeaStateComponent");
			BaseContainerList templates;
			float scale = 1;
			float step;
			if (controller)
			{
				controller.Get("m_fFlashHeightStep", step);
				controller.Get("m_fTimingScale", scale);
				templates = controller.GetObjectArray("m_aTemplates");
			}
			m_fPrefabFlashHeightStep = step;
			m_Stats.m_aCodes.Clear();
			m_Stats.m_aWaveHeights.Clear();
			m_Stats.m_aSeconds.Clear();
			for (int code = 0; code <= 9; code++)
			{
				for (int i = 0; templates && i < templates.Count(); i++)
				{
					BaseContainer entry = templates.Get(i);
					int entryCode;
					float height, seconds;
					if (!entry.Get("m_iCode", entryCode) || entryCode != code)
						continue;
					entry.Get("m_fWaveHeight", height);
					entry.Get("m_fTransitionSeconds", seconds);
					m_Stats.m_aCodes.Insert(code);
					m_Stats.m_aWaveHeights.Insert(height);
					m_Stats.m_aSeconds.Insert(seconds * Math.Max(0.01, scale));
				}
			}
		}
		m_Stats.m_sSource = "Edit mode";
		m_Stats.m_fFlashHeightStep = m_fPrefabFlashHeightStep;
	}

	protected static int Flashes(float height, float step)
	{
		int flashes = Math.Ceil(height / step - 0.0001);
		return Math.Max(1, flashes);
	}

	protected static string Metres(float height)
	{
		return height.ToString(-1, 2) + " m";
	}

	protected static string StateText(float state)
	{
		int code = Math.Round(state);
		if (state == code)
			return code.ToString();
		return state.ToString(-1, 2);
	}
}
