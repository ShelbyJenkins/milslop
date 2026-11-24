//! A deck's world velocity is not a character's walking speed. Keep native head-bob timing and
//! stance/freelook behavior, but feed it the physical link's relative velocity on a flight deck.
modded class SCR_CharacterCameraHandlerComponent
{
	private override void UpdateViewBob(float pDt)
	{
		IEntity linked;
		if (m_AnimationComponent && m_AnimationComponent.PhysicsIsLinked())
			linked = m_AnimationComponent.GetLinkedEntity();
		if (!linked || !linked.GetRootParent().FindComponent(CBM_FlightDeckComponent))
		{
			super.UpdateViewBob(pDt);
			return;
		}

		// The native updater has no speed override; these are its filters and phase progression.
		float freeLook;
		if (m_ControllerComponent.IsFreeLookEnabled() || m_ControllerComponent.IsTrackIREnabled())
			freeLook = 1;
		m_fBobFreelokFilter = Math.SmoothCD(m_fBobFreelokFilter, freeLook, m_fBobFreelokFilterVel, 0.3, 1000, pDt);

		float speed = m_AnimationComponent.PhysicsGetLocalVelocity().Length();
		m_fBob_ScaleFast = Math.Clamp(speed / Math.Max(m_AnimationComponent.GetTopSpeed(-1, false), 0.1), 0, 1);
		m_fBob_ScaleSlow += (m_fBob_ScaleFast - m_fBob_ScaleSlow) * (pDt * 4);
		m_fBob_ScaleFast = Math.Pow(m_fBob_ScaleSlow, 3);
		m_fBob_ScaleFast = Math.Clamp(m_fBob_ScaleFast * (1 + m_fBobFreelokFilter), 0, 1);
		if (m_fBob_ScaleFast < 0.01)
		{
			m_fBob_Up *= 1 - pDt;
			m_fBob_Right *= 1 - pDt;
			return;
		}

		float stanceScale = 0.5;
		int stance = m_ControllerComponent.GetStance();
		if (stance == ECharacterStance.PRONE)
			stanceScale = 0.25;
		else if (stance == ECharacterStance.CROUCH)
			stanceScale = 0.55;
		m_fBob_Up += Math.Clamp(pDt * 2 * stanceScale * m_fBob_ScaleFast, 0, 1);
		if (m_fBob_Up >= 1)
			m_fBob_Up -= 1;
		m_fBob_Right += Math.Clamp(pDt * 2.5 * stanceScale * m_fBob_ScaleFast, 0, 1);
		if (m_fBob_Right >= 1)
			m_fBob_Right -= 1;
	}
}
