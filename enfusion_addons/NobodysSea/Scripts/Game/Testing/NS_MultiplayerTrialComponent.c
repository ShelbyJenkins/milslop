[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Validates that a client joining a dedicated server shows its sea at once, with the server's wave height.")]
class NS_MultiplayerTrialComponentClass : ScriptComponentClass
{
}

class NS_MultiplayerTrialComponent : ScriptComponent
{
	protected static const int ROUGH = 6;
	protected static const float SETTLE_SECONDS = 5;
	protected static const float SAMPLE_SECONDS = 30;
	protected static const float SAMPLE_INTERVAL = 0.1;
	// Eight probes a side cover the 1111 m simulation patch.
	protected static const int PROBES_PER_SIDE = 8;
	protected static const float PROBE_SPACING = 138.875;

	protected NS_SeaStateComponent m_Sea;
	protected ref NS_SeaStateTemplate m_Rough;
	protected float m_fRequestedAt = -1;
	protected bool m_bDone;
	// On the client, the Height Correction it first showed.
	protected float m_fShown;
	// When this machine first showed State 6.
	protected float m_fRoughAt = -1;
	protected float m_fNextSample;
	protected ref NS_RunningHs m_Waves = new NS_RunningHs();

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		NS_TrialUtils.Begin(this, owner, false);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bDone || !FindSea(owner))
			return;
		float now = owner.GetWorld().GetWorldTime() / 1000;
		if (Replication.IsClient())
			ObserveClient(owner.GetWorld(), now);
		else
			DriveServer(owner.GetWorld(), now);
	}

	protected bool FindSea(IEntity owner)
	{
		if (m_Sea)
			return true;
		IEntity controller = owner.GetWorld().FindEntityByName("NS_SeaStateController");
		if (controller)
			m_Sea = NS_SeaStateComponent.Cast(controller.FindComponent(NS_SeaStateComponent));
		if (!m_Sea)
			return false;
		m_Rough = NS_TrialUtils.ReadPreset(ROUGH);
		if (!m_Rough)
			Fail("material_presets_unreadable");
		return !m_bDone;
	}

	protected void DriveServer(BaseWorld world, float now)
	{
		if (m_fRequestedAt < 0)
		{
			m_fRequestedAt = now;
			if (!m_Sea.SetSeaState(ROUGH, 0))
				Fail("rough_rejected");
			return;
		}
		if (m_fRoughAt < 0)
		{
			// The step shows at its flash, published 1.5 s ahead.
			if (ShowsRough())
			{
				m_fRoughAt = now;
				Print("NS_MP event=ready", LogLevel.NORMAL);
			}
			else if (now > m_fRequestedAt + 10)
				Fail("rough_sea_not_shown");
			return;
		}
		if (SampleWaves(world, now))
			Complete();
	}

	protected void ObserveClient(BaseWorld world, float now)
	{
		int code = m_Sea.GetTargetSeaState();
		if (code < 0)
			return;
		float shown = m_Sea.GetShownOceanHeightCorrection();
		if (m_fRoughAt < 0)
		{
			m_fShown = shown;
			m_fRoughAt = now;
			if (code != ROUGH)
				Fail("joined_at_code_" + code.ToString());
			else if (m_Sea.IsFlashShowing())
				Fail("joined_under_a_flash");
			else if (!ShowsRough())
				Fail("first_sea_differs_from_preset");
			return;
		}
		if (m_Sea.IsFlashShowing() || shown != m_fShown)
			Fail("sea_changed_after_joining");
		else if (SampleWaves(world, now))
			Complete();
	}

	//! True once reported. It pools a probe grid because one probe sees too few waves in the sample to compare peers.
	protected bool SampleWaves(BaseWorld world, float now)
	{
		if (now < m_fRoughAt + SETTLE_SECONDS || now < m_fNextSample)
			return false;
		vector origin = GetOwner().GetOrigin();
		float centre = (PROBES_PER_SIDE - 1) * 0.5;
		for (int i = 0; i < PROBES_PER_SIDE; i++)
		{
			for (int j = 0; j < PROBES_PER_SIDE; j++)
				m_Waves.Add(world.GetOceanHeight(origin[0] + PROBE_SPACING * (i - centre), origin[2] + PROBE_SPACING * (j - centre)));
		}
		m_fNextSample = now + SAMPLE_INTERVAL;
		if (now < m_fRoughAt + SETTLE_SECONDS + SAMPLE_SECONDS)
			return false;
		Print(string.Format("%1 event=hs hs_m=%2", Tag(), m_Waves.Hs()), LogLevel.NORMAL);
		return true;
	}

	//! The controller's Independent mode shows the preset's own values.
	protected bool ShowsRough()
	{
		return m_Sea.GetShownOceanHeightCorrection() == m_Rough.m_aSimulation[0]
			&& m_Sea.GetCurrentOceanWindSpeed() == m_Rough.m_fWindSpeed && m_Sea.GetCurrentOceanAmplitude() == m_Rough.m_fAmplitude;
	}

	protected void Complete()
	{
		m_bDone = true;
		Print(Tag() + " event=complete result=PASS", LogLevel.NORMAL);
	}

	protected string Tag()
	{
		if (Replication.IsClient())
			return "NS_MP_CLIENT";
		return "NS_MP";
	}

	protected void Fail(string reason)
	{
		m_bDone = true;
		Print(string.Format("%1 event=error reason=%2", Tag(), reason), LogLevel.ERROR);
	}
}
