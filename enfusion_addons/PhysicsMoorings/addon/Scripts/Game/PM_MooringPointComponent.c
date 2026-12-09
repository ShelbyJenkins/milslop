enum PM_EMooringAnchorMode
{
	AUTO_TERRAIN,
	MANUAL,
	FASTENER
}

[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Line attachment: a one-time terrain trace along an angle and maximum distance, a named logical anchor, or a fastener traced onto whatever its lead meets. With a damage manager on the same entity, the point is a fitting with its own health that a wrench can dismantle, repair and reset.")]
class PM_MooringPointComponentClass : PM_CableFittingComponentClass {}

//! One line on the parent mooring body, with its origin at the mounting eye.
//! A damage manager gives the point independent fitting health in every anchor mode.
//! Destruction releases the line; reset reattaches it through the mooring.
class PM_MooringPointComponent : PM_CableFittingComponent
{
	[Attribute("0", UIWidgets.ComboBox, "Auto Terrain traces terrain once; Manual binds a named PM_MooringAnchor. Both draw cables. Fastener traces the full Lead onto a body or ground, draws no rope and keeps its hardware after breaking.", enums: ParamEnumArray.FromEnum(PM_EMooringAnchorMode), category: "Anchor")]
	protected PM_EMooringAnchorMode m_eAnchorMode;

	[Attribute("", UIWidgets.EditBox, "Unique scene name of a PM_MooringAnchor marker. Parent the marker to a dynamic body for a moving endpoint. Manual mode only.", category: "Anchor")]
	protected string m_sAnchorName;

	[Attribute("45", UIWidgets.EditBox, "Permanent Auto Terrain cable trace angle below world horizontal, in degrees. Lead supplies the azimuth; live pitch and roll do not redirect it. Operated boat anchors always trace vertically and ignore this angle.", params: "0 90", category: "Anchor")]
	protected float m_fAnchorAngle;

	[Attribute("30", UIWidgets.EditBox, "Maximum trace distance from the reference mouth, in metres. Auto Terrain anchors at the first terrain hit, or at this distance on a miss. For operated boat anchors this is the maximum vertical depth below the mouth. Fastener traces to the first body or ground within this distance.", params: "0.01 inf", category: "Anchor")]
	protected float m_fAnchorDistance;

	[Attribute("1 0 0", UIWidgets.EditBox, "Direction in this point's coordinates; its length does not matter. Auto Terrain uses its horizontal projection as the trace bearing; Fastener traces along the full direction.", category: "Anchor")]
	protected vector m_vLead;

	[Attribute("0", UIWidgets.CheckBox, "Take the trace bearing from the socket's initial +X axis instead of Lead. Socket swivel never moves an automatic anchor.", category: "Anchor")]
	protected bool m_bUseSocketLead;

	[Attribute("0", UIWidgets.EditBox, "Cable mouth along the socket's local +X axis, in metres. Without a socket, the distance from this point's origin along Lead.", params: "0 inf", category: "Fitting")]
	protected float m_fMouthDistance;

	[Attribute("0.3", UIWidgets.EditBox, "Stretch beyond the rest length that breaks a Fastener, in metres. Zero disables stretch breaking. Other modes break at the mooring's Break Strain.", params: "0 inf", category: "Breaking")]
	protected float m_fFastenerBreakStretch;

	[Attribute("0", UIWidgets.CheckBox, "Joint at a Fastener's mouth, with Pin Play along each axis. Dynamic anchors join the bodies and suppress their collisions while any pin holds; static anchors pin to the world. Fastener Break Stretch still applies; reset recreates the pin after winching. Off holds by the line's force.", category: "Fitting")]
	protected bool m_bPin;

	[Attribute("0.01", UIWidgets.EditBox, "Play of a pinned Fastener's joint, in metres each way along every axis, so the pin gives a little before it carries load instead of fighting every small movement. Zero locks it.", params: "0 inf", category: "Fitting")]
	protected float m_fPinPlay;

	[Attribute("-1", UIWidgets.EditBox, "Impulse in newton seconds that parts a pinned Fastener's joint natively, after which its line's stretch check breaks the fastener. Negative never parts it natively, so only damage, the stretch check or a destroyed anchor body break it.", category: "Breaking")]
	protected float m_fPinBreakImpulse;

	[Attribute("-1", UIWidgets.EditBox, "Fastener mouth clearance above its traced surface, in metres along Lead. A nonnegative value on any fastener seats the body at startup by changing height, pitch and roll while preserving horizontal position and heading. Negative leaves its placed pose.", category: "Fitting")]
	protected float m_fSeatHeight;

	[Attribute("0", UIWidgets.EditBox, "Distance in metres a Fastener holding by its line slides along this point's local Z axis, either way from where it was fastened, before the line pulls or stretches. Zero holds it in place along that axis too. A pinned fastener does not slide.", params: "0 inf", category: "Fitting")]
	protected float m_fSlideTravel;

	//! A Fastener that met nothing to hold; it takes no damage or wrench work until it fastens.
	[RplProp(onRplName: "OnUnfastenedChanged")]
	protected bool m_bUnfastened;

	protected ref ScriptInvokerVoid m_OnUnfastenedChanged;

	PM_EMooringAnchorMode GetAnchorMode()
	{
		return m_eAnchorMode;
	}

	string GetAnchorName()
	{
		return m_sAnchorName;
	}

	float GetAnchorAngle()
	{
		return m_fAnchorAngle;
	}

	float GetAnchorDistance()
	{
		return m_fAnchorDistance;
	}

	vector GetLead()
	{
		return m_vLead;
	}

	bool UsesSocketLead()
	{
		return m_bUseSocketLead;
	}

	float GetMouthDistance()
	{
		return m_fMouthDistance;
	}

	float GetFastenerBreakStretch()
	{
		return m_fFastenerBreakStretch;
	}

	bool PinsOnBody()
	{
		return m_bPin;
	}

	float GetPinBreakImpulse()
	{
		return m_fPinBreakImpulse;
	}

	float GetPinPlay()
	{
		return m_fPinPlay;
	}

	float GetSlideTravel()
	{
		return m_fSlideTravel;
	}

	float GetSeatHeight()
	{
		return m_fSeatHeight;
	}

	bool IsUnfastened()
	{
		return m_bUnfastened;
	}

	//! Invoked on every machine when the point fastens or is found unfastened.
	ScriptInvokerVoid GetOnUnfastenedChanged()
	{
		if (!m_OnUnfastenedChanged)
			m_OnUnfastenedChanged = new ScriptInvokerVoid();
		return m_OnUnfastenedChanged;
	}

	//! Server: the mooring reports whether its fastener holds anything.
	void SetUnfastened(bool unfastened)
	{
		if (Replication.IsClient() || unfastened == m_bUnfastened)
			return;

		m_bUnfastened = unfastened;
		Replication.BumpMe();
		DamageManagerComponent damage = GetDamage();
		if (damage)
			damage.EnableDamageHandling(!unfastened);
		OnUnfastenedChanged();
	}

	protected void OnUnfastenedChanged()
	{
		if (m_OnUnfastenedChanged)
			m_OnUnfastenedChanged.Invoke();
	}

	override bool CanDismantle()
	{
		return !m_bUnfastened && super.CanDismantle();
	}

	override bool CanRepair()
	{
		return !m_bUnfastened && super.CanRepair();
	}
}
