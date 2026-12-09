// Moves the climber of a bent rope ladder onto the next stretch as it passes a bend.
modded class SCR_CharacterCommandHandlerComponent
{
	// The engine drops a descending climber that keeps moving through the change,
	// so its movement rests this long (seconds).
	protected static const float RL_REST = 0.3;
	// It also drops one that changes during a slide or within 1 s of standing still (1.2 s
	// was safe), so the change waits until the climber has climbed this long (seconds).
	protected static const float RL_SETTLE = 1.6;
	// To have climbed that long by the bend, a climber this near a bend (metres) keeps its
	// heading at walking pace whatever its input. Ending a slide lifts the climber by up to
	// a step, so one still asking to slide stays near that much further out.
	protected static const float RL_NEAR = 0.96;
	protected static const float RL_SLIDE_LIFT = 0.48;
	// A climber standing this long (seconds) near a bend is blocked, and has its input back.
	protected static const float RL_BLOCKED = 0.5;

	protected RL_RopeLadderEntity m_RL_Ladder;
	protected AnimationTagID m_RL_IdleTag;
	protected int m_iRL_Stretch;
	protected float m_fRL_Heading;
	protected float m_fRL_Rest;
	protected float m_fRL_Settled;
	protected float m_fRL_Stood;
	protected bool m_bRL_Climbing;
	protected bool m_bRL_Near;
	protected bool m_bRL_Remote;

	// Handlers that run before HandleLadders, such as swimming, can take every frame between
	// two climbs. A change of stretch starts the ladder command again and keeps the climb.
	override void OnCommandActivate(int pCmdId)
	{
		if (pCmdId != ECharacterCommandIDs.LADDER)
			m_bRL_Climbing = false;
		super.OnCommandActivate(pCmdId);
	}

	override bool HandleLadders(CharacterInputContext pInputCtx, float pDt, int pCurrentCommandID)
	{
		if (pCurrentCommandID != ECharacterCommandIDs.LADDER)
			return HandleLaddersDefault(pInputCtx, pDt, pCurrentCommandID);
		if (!m_bRL_Climbing)
		{
			m_bRL_Climbing = true;
			m_bRL_Near = false;
			m_fRL_Heading = 0;
			m_fRL_Rest = 0;
			m_fRL_Settled = 0;
			m_fRL_Stood = 0;
			m_RL_Ladder = RL_RopeLadderEntity.FindBent(GetTargetLadder(), m_iRL_Stretch);
			m_RL_IdleTag = GameAnimationUtils.RegisterAnimationTag("TagLadderIdle");
			RplComponent rpl = RplComponent.Cast(m_OwnerEntity.FindComponent(RplComponent));
			m_bRL_Remote = rpl && !rpl.IsOwner();
		}
		if (m_RL_Ladder)
		{
			float speed;
			vector direction;
			pInputCtx.GetMovement(speed, direction);
			vector position = m_OwnerEntity.GetOrigin();
			int stretch = m_iRL_Stretch;
			LadderComponent ladder = m_RL_Ladder.LadderAt(position, stretch);
			bool sliding = speed > 1 && direction[2] < 0;
			float fromBend = m_RL_Ladder.FromBend(position, m_iRL_Stretch);
			m_bRL_Near = fromBend < RL_NEAR || (m_bRL_Near && sliding && fromBend < RL_NEAR + RL_SLIDE_LIFT);
			m_fRL_Rest -= pDt;
			m_fRL_Settled += pDt;
			m_fRL_Stood += pDt;
			if (m_CharacterAnimComp.IsPrimaryTag(m_RL_IdleTag))
				m_fRL_Settled = 0;
			else
				m_fRL_Stood = 0;
			if (!m_bRL_Near || m_fRL_Heading == 0 || m_fRL_Stood > RL_BLOCKED)
			{
				// 1 up, -1 down
				m_fRL_Heading = 0;
				if (speed > 0 && direction[2] != 0)
					m_fRL_Heading = direction[2] / Math.AbsFloat(direction[2]);
			}
			if (m_fRL_Rest > 0)
				pInputCtx.SetMovement(0, vector.Zero);
			else if (m_bRL_Near && m_fRL_Heading != 0)
				pInputCtx.SetMovement(1, Vector(0, 0, m_fRL_Heading));
			else if (sliding)
				m_fRL_Settled = 0;
			// The server's copy of a client's climber follows where the client has taken it: the
			// engine leaves that copy standing after a slide, so its own clock would never run.
			if (stretch != m_iRL_Stretch && (m_bRL_Remote || m_fRL_Settled >= RL_SETTLE))
			{
				m_iRL_Stretch = stretch;
				m_fRL_Rest = RL_REST;
				StartCommand_Ladder(ladder);
				return true;
			}
		}
		return HandleLaddersDefault(pInputCtx, pDt, pCurrentCommandID);
	}
}
