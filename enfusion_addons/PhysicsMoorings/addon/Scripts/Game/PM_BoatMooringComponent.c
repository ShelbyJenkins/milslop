[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Mooring capture physics shared by operated mooring points. Tie off and Untie use cable replication and fitting maintenance; anchor group commands exclude these lines.")]
class PM_BoatMooringComponentClass : PM_OperatedCableComponentClass {}

class PM_BoatMooringComponent : PM_OperatedCableComponent
{
	[Attribute("mooring line", UIWidgets.EditBox, "Name shown by Tie off and Untie.", category: "Mooring")]
	protected string m_sLineLabel;

	[Attribute("0", UIWidgets.CheckBox, "Tie automatically when the world starts, giving up with a warning after 30 s. Give this point and its mate the same Spawn Pair value; at least one end must have Start Tied enabled. Moving bodies require a pair label; empty labels only auto-pair to a fixed point. Untying leaves it free until a player ties it again.", category: "Mooring")]
	protected bool m_bStartTied;

	[Attribute("0", UIWidgets.EditBox, "Rope length in metres after tying, before Cable Slack. A pair uses the larger length from its two points. Capture Time controls the gradual take-up; zero brings the fittings together.", params: "0 inf", category: "Mooring")]
	protected float m_fMooredLength;

	float GetMooredLength()
	{
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode())
			GetComponentSource(GetOwner()).Get("m_fMooredLength", m_fMooredLength);
#endif
		return Math.Max(0, m_fMooredLength);
	}

	[Attribute("6", UIWidgets.EditBox, "Maximum distance to another free mooring point when tying, in metres. Both points must be within their tie range. Rechecked on the server; Untie remains available outside this range.", params: "0.1 inf", category: "Mooring")]
	protected float m_fMaximumTieDistance;

	[Attribute("1", UIWidgets.EditBox, "Maximum relative horizontal speed when tying to another boat or dock, in m/s. Both points must allow the current speed. Zero allows any speed. Untying is always allowed.", params: "0 inf", category: "Mooring")]
	protected float m_fMaximumTieSpeed;

	[Attribute("3", UIWidgets.EditBox, "Seconds to take up the line smoothly from its current span to each point's Moored Length plus Cable Slack. Uses the dock capture ramp and the cable's normal stiffness, damping and break limits. Untie cancels the pull.", params: "0.1 inf", category: "Mooring")]
	protected float m_fCaptureTime;

	[RplProp()]
	protected WorldTimestamp m_TieStartedAt;
	[RplProp()]
	protected ref array<float> m_aTieFromLengths = {};
	protected bool m_bCaptureRopes;

	string GetLineLabel() { return m_sLineLabel; }

	override protected bool CanPredictFixedLine(PM_MooringLineState state)
	{
		return state.m_eAnchorMode == PM_EMooringAnchorMode.MANUAL && state.m_iLineIndex < m_aTieFromLengths.Count();
	}

	float GetCaptureSecondsRemaining()
	{
		if (!IsDeployed() || m_aTieFromLengths.IsEmpty())
			return 0;
		ChimeraWorld world = GetGame().GetWorld();
		return Math.Max(0, m_TieStartedAt.PlusSeconds(Math.Max(0.1, m_fCaptureTime)).DiffSeconds(world.GetServerTimestamp()));
	}

	protected bool DeployMooring()
	{
		string reason;
		if (Replication.IsClient() || !CanDeploy(reason))
			return false;
		DeployLines();
		m_aTieFromLengths.Clear();
		Replication.BumpMe();
		return true;
	}

	override protected float GetAssignedCableLength(PM_MooringLineState state, vector referenceMouth, vector anchor)
	{
		float length = GetTiedLength();
		if (state.m_iLineIndex == 0)
		{
			ChimeraWorld world = GetGame().GetWorld();
			m_TieStartedAt = world.GetServerTimestamp();
		}
		m_aTieFromLengths.Resize(state.m_iLineIndex + 1);
		m_aTieFromLengths[state.m_iLineIndex] = Math.Max(length, vector.Distance(referenceMouth, anchor));
		return length;
	}

	protected float GetTiedLength()
	{
		return Math.Max(0.01, GetMooredLength() + m_fSlack);
	}

	override protected float GetCableForceRestLength(PM_MooringLineState state, float physicalRestLength)
	{
		return CaptureLength(state.m_iLineIndex, physicalRestLength);
	}

	protected float CaptureLength(int line, float restLength)
	{
		float remaining = GetCaptureSecondsRemaining();
		if (remaining <= 0 || line >= m_aTieFromLengths.Count())
			return restLength;
		float progress = 1 - remaining / Math.Max(0.1, m_fCaptureTime);
		return restLength + (m_aTieFromLengths[line] - restLength) * PM_GuidedPull.RampGapLeft(progress);
	}

	override protected bool UpdateRopes(IEntity owner)
	{
		bool ready = super.UpdateRopes(owner);
		bool capturing = GetCaptureSecondsRemaining() > 0;
		if (!ready || (!capturing && !m_bCaptureRopes))
			return ready;
		m_bCaptureRopes = capturing;
		foreach (int row, PM_MooringRope rope : m_aRopes)
		{
			int at = row * ROPE_STRIDE;
			if (!rope.m_Rope || rope.m_fReleasedAt >= 0 || at + ROPE_STRIDE > m_aRopeLines.Count())
				continue;
			int line = m_aRopeLines[at + 7];
			if (!IsLineSnapped(line))
				rope.m_Rope.SetLength(CaptureLength(line, m_aRopeLines[at + 6]), 0);
		}
		return true;
	}

	protected IEntity FindMooringTarget(PM_CableFittingComponent point)
	{
		return null;
	}

	protected vector GetTieVelocity(IEntity body)
	{
		return body.GetPhysics().GetVelocity();
	}

	protected bool CanDeploy(out string reason)
	{
		reason = "";
		IEntity body = GetMooringBody();
		if (!IsReady())
			reason = "Mooring needs a parent boat";
		else if (IsBodyDestroyed(body))
			reason = "The boat is destroyed";
		else if (IsDeployed())
			reason = "Mooring is already tied";
		if (!reason.IsEmpty())
			return false;
		vector velocity = GetTieVelocity(body);
		velocity[1] = 0;
		if (m_fMaximumTieSpeed > 0 && velocity.Length() > m_fMaximumTieSpeed)
		{
			reason = "Slow the boat before tying off";
			return false;
		}
		int points;
		IEntity child = GetOwner().GetChildren();
		while (child)
		{
			PM_CableFittingComponent point = PM_CableFittingComponent.Cast(child.FindComponent(PM_CableFittingComponent));
			if (point)
			{
				points++;
				if (point.IsDestroyed() || point.IsResetting())
					reason = "Repair and reset the mooring fitting first";
				else
				{
					IEntity marker = FindMooringTarget(point);
					PM_MooringAnchorComponent endpoint;
					if (marker)
						endpoint = PM_MooringAnchorComponent.Cast(marker.FindComponent(PM_MooringAnchorComponent));
					if (!endpoint || endpoint.GetAnchorBody() == body)
						reason = "Bring a free mooring point within range";
					else if (vector.Distance(GetAnchorMouthWorld(child), marker.GetOrigin()) > m_fMaximumTieDistance)
						reason = "Move the boat closer to the mooring endpoint";
				}
				if (!reason.IsEmpty())
					return false;
			}
			child = child.GetSibling();
		}
		if (points == 0 || points > MAX_LINES)
			reason = "Mooring needs between 1 and 32 fittings";
		return reason.IsEmpty();
	}
}
