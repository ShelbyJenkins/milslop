// Optional per-body extension point. The reusable runtime installs none.
// Extensions are local, not replicated: consumers must install corresponding
// policy on every simulating peer. Do not inject controls or transfer ownership
// from an instrumentation callback. Returning false suppresses only this
// adapter's impulse; native physics, gravity and damage are unaffected.
class LLG_MooringSimulationExtension
{
	bool CanApplyImpulse(LLG_MooringComponent line) { return true; }
	void Fixed(float dt) {}
	void Given(IEntity owner) {}
	void Begin(IEntity owner, float dt, int lines) {}
	void Budget(IEntity owner, float blendAge, float requested, float scale, float mass) {}
	void Submitted(IEntity owner, float dt, vector impulse, vector point, vector beforeVelocity, vector afterVelocity, bool bodyPath) {}
	void Frame(IEntity owner, float dt, int lines, float blendAge) {}
}
