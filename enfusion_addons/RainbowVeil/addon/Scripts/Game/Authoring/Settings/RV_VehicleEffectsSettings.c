// Runtime values for the unified vehicle effects system.
class RV_VehicleEffectsSettings
{
	// Shared.
	bool m_bVehicleEffectsEnabled;
	int m_iVehicleEffectsTickIntervalMs;
	float m_fVehicleEffectsStartPercentage;
	float m_fVehicleEffectsEndPercentage;
	float m_fVehicleEffectsStrengthExponent;

	// Impairment.
	bool m_bVehicleImpairmentEnabled;
	float m_fVehicleImpairmentDragCoefficient;
	float m_fVehicleImpairmentMaximumDeceleration;
	bool m_bVehicleImpairmentResistClimb;
	float m_fVehicleImpairmentMaximumClimbDeceleration;
	float m_fVehicleImpairmentInboundScale;

	// Damage.
	bool m_bVehicleDamageEnabled;
	float m_fMaximumVehicleDamageFractionPerSecond;

	// Feedback.
	bool m_bVehicleFeedbackEnabled;
	vector m_vVehicleFeedbackLocalOffset;
	ResourceName m_rVehicleFeedbackCoronaParticle;
	ResourceName m_rVehicleFeedbackEngineParticle;
	float m_fVehicleFeedbackMaximumRandomBirthRate = 55;
	string m_sVehicleFeedbackSoundEventPrefix;
	float m_fVehicleFeedbackSoundVolume;
	ResourceName m_rVehicleFeedbackPrefab;
}
