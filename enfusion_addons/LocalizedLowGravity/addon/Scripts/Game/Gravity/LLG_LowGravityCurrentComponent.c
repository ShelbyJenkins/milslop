[ComponentEditorProps(category: "GameScripted/Localized Low Gravity", description: "Carries bodies in this entity's low-gravity zone along one heading.")]
class LLG_LowGravityCurrentComponentClass : LLG_LowGravityFlowComponentClass {}

class LLG_LowGravityCurrentComponent : LLG_LowGravityFlowComponent
{
	[Attribute("3", UIWidgets.EditBox, "Current speed, m/s.", "0 50 0.1", category: "Flow")]
	protected float m_fSpeed;
	[Attribute("0", UIWidgets.Slider, "Direction the current flows, degrees clockwise from world north (+Z).", "0 360 1", category: "Flow")]
	protected float m_fHeading;

	override vector TargetVelocity(vector position)
	{
		float heading = m_fHeading * Math.DEG2RAD;
		return Vector(Math.Sin(heading), 0, Math.Cos(heading)) * m_fSpeed;
	}

#ifdef WORKBENCH
	override protected void DrawArrows(vector centre)
	{
		DrawArrow(centre, TargetVelocity(centre));
	}
#endif
}
