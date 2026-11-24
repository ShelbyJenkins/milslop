[ComponentEditorProps(category: "GameScripted/MotorPool/Automation", description: "Boards an AI pilot, starts the vehicle's navigation when ready, and monitors route progress. The consumer owns recovery after a stop.")]
class MP_VehicleNavigationPilotComponentClass : MP_VehiclePilotComponentClass {}

class MP_VehicleNavigationPilotComponent : MP_VehiclePilotComponent
{
	protected MP_VehicleNavigationComponent m_Navigation;

	protected override void OnPilotReady()
	{
		m_Navigation = MP_VehicleNavigationComponent.FindNavigation(GetOwner());
		if (!m_Navigation || !m_Navigation.Start(GetDriver(), GetGroup()))
		{
			Stop("navigation_start");
			return;
		}
		ResetProgress(0, m_Navigation.GetPath().m_fStartTime);
	}

	protected override void UpdateAutomation()
	{
		if (!m_Navigation || !m_Navigation.GetPath())
		{
			Stop("navigation_stopped");
			return;
		}
		MP_VehiclePath path = m_Navigation.GetPath();
		if (!m_Navigation.IsRunning())
		{
			if (path.m_bEnded) Stop("completed");
			else Stop("navigation_stopped");
			return;
		}
		// A completed open course keeps navigation active to hold the brakes.
		if (path.m_bEnded) ResetProgress(path.m_fProgress);
		else ReportProgress(path.m_fProgress);
	}

	protected override void OnPilotStopped(string reason)
	{
		if (m_Navigation) m_Navigation.Stop();
	}
}
