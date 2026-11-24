// The fire button hits a beach ball. While the local player's character has
// empty hands and a ball is within reach in front of the camera, the ball's
// input context takes the fire button. A press asks the server to hit the
// ball.
modded class SCR_PlayerController
{
	protected static const string NS_BEACH_BALL_CONTEXT = "NS_BeachBallContext";
	// The hitter sees the ball and itself ahead of the server.
	protected static const float NS_BEACH_BALL_HIT_SLACK = 1;

	protected override void UpdateLocalPlayerController()
	{
		super.UpdateLocalPlayerController();
		if (!m_bIsLocalPlayerController)
			return;
		InputManager inputManager = GetGame().GetInputManager();
		if (inputManager)
			inputManager.AddActionListener("CharacterFire", EActionTrigger.DOWN, NS_OnBeachBallHit);
	}

	override void OnUpdate(float timeSlice)
	{
		super.OnUpdate(timeSlice);
		if (!m_bIsLocalPlayerController || GetGame().GetMenuManager().IsAnyMenuOpen())
			return;
		SCR_ChimeraCharacter character;
		vector look;
		if (NS_FindBeachBall(character, look))
			GetGame().GetInputManager().ActivateContext(NS_BEACH_BALL_CONTEXT);
	}

	protected NS_BeachBallComponent NS_FindBeachBall(out SCR_ChimeraCharacter character, out vector look)
	{
		character = SCR_ChimeraCharacter.Cast(GetControlledEntity());
		CameraManager cameras = GetGame().GetCameraManager();
		if (!character || !cameras)
			return null;
		CameraBase camera = cameras.CurrentCamera();
		if (!camera)
			return null;
		vector view[4];
		camera.GetWorldCameraTransform(view);
		look = view[2];
		return NS_BeachBallComponent.FindHitTarget(character, look);
	}

	protected void NS_OnBeachBallHit(float value = 0, EActionTrigger reason = 0)
	{
		if (!m_bIsLocalPlayerController || GetGame().GetMenuManager().IsAnyMenuOpen())
			return;
		SCR_ChimeraCharacter character;
		vector look;
		NS_BeachBallComponent ball = NS_FindBeachBall(character, look);
		if (!ball)
			return;
		RplComponent rpl = RplComponent.Cast(ball.GetOwner().FindComponent(RplComponent));
		if (rpl)
			Rpc(NS_RpcAsk_HitBeachBall, rpl.Id(), look);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void NS_RpcAsk_HitBeachBall(RplId ballId, vector look)
	{
		RplComponent rpl = RplComponent.Cast(Replication.FindItem(ballId));
		if (!rpl || !rpl.GetEntity())
			return;
		NS_BeachBallComponent ball = NS_BeachBallComponent.Cast(rpl.GetEntity().FindComponent(NS_BeachBallComponent));
		if (ball)
			ball.Hit(SCR_ChimeraCharacter.Cast(GetControlledEntity()), look, NS_BEACH_BALL_HIT_SLACK);
	}
}
