enum TW_ESmokeOverrideType
{
	FLOAT,
	INTEGER,
	BOOLEAN,
	VECTOR
}

// One replayable runtime override. PTC curves and material bindings are not
// represented here because Enfusion does not expose them through Particles.
class TW_SmokeEmitterOverride
{
	protected int m_iEmitterIndex;
	protected EmitterParam m_eParam;
	protected TW_ESmokeOverrideType m_eType;
	protected float m_fFloatValue;
	protected int m_iIntegerValue;
	protected bool m_bBooleanValue;
	protected vector m_vVectorValue;

	bool Matches(int emitterIndex, EmitterParam param)
	{
		return m_iEmitterIndex == emitterIndex && m_eParam == param;
	}

	int GetEmitterIndex()
	{
		return m_iEmitterIndex;
	}

	float GetFloat() { return m_fFloatValue; }
	bool GetBoolean() { return m_bBooleanValue; }

	void SetFloat(int emitterIndex, EmitterParam param, float value)
	{
		m_iEmitterIndex = emitterIndex;
		m_eParam = param;
		m_eType = TW_ESmokeOverrideType.FLOAT;
		m_fFloatValue = value;
	}

	void SetInteger(int emitterIndex, EmitterParam param, int value)
	{
		m_iEmitterIndex = emitterIndex;
		m_eParam = param;
		m_eType = TW_ESmokeOverrideType.INTEGER;
		m_iIntegerValue = value;
	}

	void SetBoolean(int emitterIndex, EmitterParam param, bool value)
	{
		m_iEmitterIndex = emitterIndex;
		m_eParam = param;
		m_eType = TW_ESmokeOverrideType.BOOLEAN;
		m_bBooleanValue = value;
	}

	void SetVector(int emitterIndex, EmitterParam param, vector value)
	{
		m_iEmitterIndex = emitterIndex;
		m_eParam = param;
		m_eType = TW_ESmokeOverrideType.VECTOR;
		m_vVectorValue = value;
	}

	void Apply(notnull Particles particles)
	{
		ApplyTo(particles, m_iEmitterIndex);
	}

	// Composed smoke sources address a member slot with the emitter index and
	// apply its overrides to emitter 0 of that slot's spawned effect.
	void ApplyTo(notnull Particles particles, int targetEmitterIndex)
	{
		if (m_eType == TW_ESmokeOverrideType.FLOAT)
			particles.SetParam(targetEmitterIndex, m_eParam, m_fFloatValue);
		else if (m_eType == TW_ESmokeOverrideType.INTEGER)
			particles.SetParam(targetEmitterIndex, m_eParam, m_iIntegerValue);
		else if (m_eType == TW_ESmokeOverrideType.BOOLEAN)
			particles.SetParam(targetEmitterIndex, m_eParam, m_bBooleanValue);
		else
			particles.SetParam(targetEmitterIndex, m_eParam, m_vVectorValue);
	}
}
