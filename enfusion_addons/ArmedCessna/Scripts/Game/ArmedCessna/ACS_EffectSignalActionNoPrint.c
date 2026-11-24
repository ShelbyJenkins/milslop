// The vanilla Update prints "Signal value = %1" on every tick until the action fires. The Cessna 172
// mod's exhaust smoke uses two of these actions, which logs about 1.5 lines per frame. Same logic, no print.
// The base attribute keeps the config loader knowing the class; without it the actions load as nothing.
[BaseContainerProps()]
modded class SCR_BaseEffectParticleSignalAction
{
	override void Update()
	{
		if (m_bPerformed)
		{
			if (m_SignalManager.GetSignalValue(m_iSignalID) == 0.0)
				m_bPerformed = false;
			return;
		}

		if (SCR_Comparer<float>.Compare(m_eOperator, (float)m_SignalManager.GetSignalValue(m_iSignalID), (float)m_fSignalValue))
		{
			m_bPerformed = true;
			PerformAction();
		}
	}
}
