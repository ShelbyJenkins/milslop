// Test-only visibility into color handoff, actual impacts and replication replay.
modded class TW_MortarSmokeImpactEffect
{
	static int TW_ImpactCount;
	static IEntity TW_LastCloud;
	static vector TW_LastImpactOrigin;
	static vector TW_LastHitPosition;

	int TW_ValidateColor() { return m_iColor; }

	override void OnEffect(IEntity pHitEntity, inout vector outMat[3], IEntity damageSource, notnull Instigator instigator, string colliderName, float speed)
	{
		bool first = !m_bImpacted;
		super.OnEffect(pHitEntity, outMat, damageSource, instigator, colliderName, speed);
		if (first && m_Cloud)
		{
			TW_ImpactCount++;
			TW_LastCloud = m_Cloud;
			TW_LastImpactOrigin = m_Owner.GetOrigin();
			TW_LastHitPosition = outMat[0];
			PrintFormat("TW_MORTAR_DROP impact origin=%1 data0=%2 data1=%3 data2=%4 color=%5", TW_LastImpactOrigin, outMat[0], outMat[1], outMat[2], m_iColor);
		}
	}
}

modded class TW_MortarSmokeDropComponent
{
	int TW_ValidateColor() { return m_iColor; }
}

modded class TW_MortarSmokeCloudComponent
{
	void TW_ValidateConfigureNow(int color)
	{
		Configure(color);
		TW_ValidatePlaybackNow();
	}

	void TW_ValidatePlaybackNow(float age = 0)
	{
		ChimeraWorld world = GetOwner().GetWorld();
		m_StartedAt = world.GetServerTimestamp().PlusSeconds(-age);
		m_Emitter.TW_ValidateInitializeNow();
		BeginPlayback();
	}

	bool TW_ValidateStarted() { return m_bStarted; }
}
