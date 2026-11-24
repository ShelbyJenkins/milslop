[ComponentEditorProps(category: "GameScripted/Baiae Bridge/Configuration", description: "Settings for the owning dock's +Z hinge: fit, travel, breaking, solver and effects.")]
class BB_DockHingeSettingsComponentClass : ScriptComponentClass {}

class BB_DockHingeSettingsComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.EditBox, "Delay before joining, in seconds. Zero joins the authored seam before waves separate the unconnected docks. A neighbour found outside the capture limits after the delay stays unjoined.", params: "0 inf", category: "Fit")]
	protected float m_fSettleTime;

	[Attribute("2", UIWidgets.EditBox, "Forward probe reach from the central pin marker, in metres.", params: "0 inf", category: "Fit")]
	protected float m_fReach;

	[Attribute("2", UIWidgets.EditBox, "Probe depth below the pin, in metres, to find the neighbouring dock's solid end wall.", params: "0 inf", category: "Fit")]
	protected float m_fProbeDrop;

	[Attribute("-25.075", UIWidgets.EditBox, "Matching pin's Z coordinate in the next dock's model space, in metres. The stock 50 m hull and pins at +/-25.075 m leave a 0.15 m seam.", category: "Fit")]
	protected float m_fTargetEndZ;

	[Attribute("0.05", UIWidgets.EditBox, "Maximum pin-position mismatch at connection, in metres. Place stock dock centres 50.15 m apart along their forward axis. A neighbour within Capture Distance is pulled to this tolerance before connecting.", params: "0 inf", category: "Fit")]
	protected float m_fConnectionTolerance;

	[Attribute("2.5626", UIWidgets.EditBox, "Largest angle between the two docks' forward axes and up axes that connects, in degrees. Author both docks with the same heading and level pose. A neighbour within Capture Angle is pulled into line before connecting.", params: "0 90", category: "Fit")]
	protected float m_fAlignmentTolerance;

	[Attribute("1", UIWidgets.EditBox, "Largest pin mismatch, in metres, that still connects: a neighbour placed this close to its seam, overlapping or apart, is pulled into place over Capture Time, with collision between the two docks off while it moves, and then connected. Zero connects only docks placed within Connection Tolerance.", params: "0 inf", category: "Fit")]
	protected float m_fCaptureDistance;

	[Attribute("5", UIWidgets.EditBox, "Largest angle between the two docks' forward axes, and between their up axes, in degrees, that a capture pull still brings into line.", params: "0 90", category: "Fit")]
	protected float m_fCaptureAngle;

	[Attribute("2", UIWidgets.EditBox, "Seconds a capture pull takes to bring a misplaced neighbour into place.", params: "0.1 inf", category: "Fit")]
	protected float m_fCaptureTime;

	[Attribute("1.5", UIWidgets.EditBox, "Relative pitch limit each way, in degrees, around the transverse pin axis, while Enable Hull Pitch Stop is off. Larger angles need more hull-end clearance.", params: "0 90", category: "Travel")]
	protected float m_fPitchLimit;

	[Attribute("1", UIWidgets.CheckBox, "Use a scripted pitch stop at Bottom/Top Pitch Limit. Its twist turns both docks about the pin without loading this pin's Break Impulse; neighbouring hinges still carry the resulting shear. Off uses the native stop at Pitch Limit, whose load the pin shares.", category: "Travel")]
	protected bool m_bEnableHullPitchStop;

	[Attribute("1.7", UIWidgets.EditBox, "Relative pitch, in degrees, at which the hull pitch stop holds the docks while their hull bottoms close toward each other across the seam. Set it just under the angle at which the hull bottoms would touch, allowing for the yaw clearance.", params: "0 90", category: "Travel")]
	protected float m_fBottomPitchLimit;

	[Attribute("6.5", UIWidgets.EditBox, "Relative pitch, in degrees, at which the hull pitch stop holds the docks while their wall tops close toward each other across the seam. Set it just under the angle at which the wall tops would touch, allowing for the yaw clearance.", params: "0 90", category: "Travel")]
	protected float m_fTopPitchLimit;

	[Attribute("0.1", UIWidgets.EditBox, "Relative yaw clearance each way, in degrees. Small pin/bushing play, not a second free hinge axis.", params: "0 90", category: "Travel")]
	protected float m_fYawLimit;

	[Attribute("0.1", UIWidgets.EditBox, "Relative roll clearance each way, in degrees.", params: "0 90", category: "Travel")]
	protected float m_fRollLimit;

	[Attribute("250000", UIWidgets.EditBox, "Central pin break impulse, in N s, not total hinge force. A finite connection also releases if the central pin separates beyond Break Separation, detecting native breakage when JOINTBREAK is missing. Zero or negative disables breaking and separation detection.", category: "Breaking")]
	protected float m_fBreakImpulse;

	[Attribute("0.03", UIWidgets.EditBox, "Gap between the docks' central pins, in metres, that must persist for Break Hold Time to latch a break after two seating steps. Detects native finite-impulse joints releasing without JOINTBREAK. This measures solver separation, not applied impulse.", params: "0 inf", category: "Breaking")]
	protected float m_fBreakSeparation;

	[Attribute("0", UIWidgets.EditBox, "Time the central pin gap must stay beyond Break Separation before the break latches, in seconds. A brief jolt, such as a nearby blast, then does not part the hinge, while a sustained pull still does. Zero latches at once.", params: "0 inf", category: "Breaking")]
	protected float m_fBreakHoldTime;

	[Attribute("10", UIWidgets.EditBox, "Seconds after world startup before load can break the hinge, allowing docks and bridges to settle. The pin starts unbreakable, then receives Break Impulse and separation checks. Clevis destruction still breaks it. Zero disables this grace period.", params: "0 inf", category: "Breaking")]
	protected float m_fUnbreakableTime;

	[Attribute("25", UIWidgets.EditBox, "Native stop lever length, metres: across the dock for yaw/roll, along it for pitch. Travel is length times sine of the angle limit. Use about half the hull length for stable constraints; the visible clevis spacing is too short. Pitch uses this only with Enable Hull Pitch Stop off.", params: "0.1 inf", category: "Solver")]
	protected float m_fStopLeverLength;

	[Attribute("1", UIWidgets.CheckBox, "Disable collision between the connected hulls. Joint limits and the authored gap must still keep their geometry clear.", category: "Solver")]
	protected bool m_bDisableDockCollision;

	[Attribute("", UIWidgets.Object, "Particle played at each visible clevis pin and sound played once at the central pin when the hinge breaks. Unset plays none.", category: "Effects")]
	protected ref PM_BreakEffect m_BreakEffect;

	[Attribute("2.75", UIWidgets.EditBox, "Distance across the dock from the central pin to each clevis joint's pin, in metres, where the break particle plays. A reset also pulls the docks together at this distance.", params: "0 inf", category: "Effects")]
	protected float m_fPinOffset;

	void ApplySettings(PM_SettingsOverlay overlay)
	{
		m_fSettleTime = overlay.ReadFloat("m_fSettleTime", m_fSettleTime);
		m_fReach = overlay.ReadFloat("m_fReach", m_fReach);
		m_fProbeDrop = overlay.ReadFloat("m_fProbeDrop", m_fProbeDrop);
		m_fTargetEndZ = overlay.ReadFloat("m_fTargetEndZ", m_fTargetEndZ);
		m_fConnectionTolerance = overlay.ReadFloat("m_fConnectionTolerance", m_fConnectionTolerance);
		m_fAlignmentTolerance = overlay.ReadFloat("m_fAlignmentTolerance", m_fAlignmentTolerance);
		m_fCaptureDistance = overlay.ReadFloat("m_fCaptureDistance", m_fCaptureDistance);
		m_fCaptureAngle = overlay.ReadFloat("m_fCaptureAngle", m_fCaptureAngle);
		m_fCaptureTime = overlay.ReadFloat("m_fCaptureTime", m_fCaptureTime);
		m_fPitchLimit = overlay.ReadFloat("m_fPitchLimit", m_fPitchLimit);
		m_bEnableHullPitchStop = overlay.ReadBool("m_bEnableHullPitchStop", m_bEnableHullPitchStop);
		m_fBottomPitchLimit = overlay.ReadFloat("m_fBottomPitchLimit", m_fBottomPitchLimit);
		m_fTopPitchLimit = overlay.ReadFloat("m_fTopPitchLimit", m_fTopPitchLimit);
		m_fYawLimit = overlay.ReadFloat("m_fYawLimit", m_fYawLimit);
		m_fRollLimit = overlay.ReadFloat("m_fRollLimit", m_fRollLimit);
		m_fBreakImpulse = overlay.ReadFloat("m_fBreakImpulse", m_fBreakImpulse);
		m_fBreakSeparation = overlay.ReadFloat("m_fBreakSeparation", m_fBreakSeparation);
		m_fBreakHoldTime = overlay.ReadFloat("m_fBreakHoldTime", m_fBreakHoldTime);
		m_fUnbreakableTime = overlay.ReadFloat("m_fUnbreakableTime", m_fUnbreakableTime);
		m_fStopLeverLength = overlay.ReadFloat("m_fStopLeverLength", m_fStopLeverLength);
		m_bDisableDockCollision = overlay.ReadBool("m_bDisableDockCollision", m_bDisableDockCollision);
		m_BreakEffect = overlay.ReadEffect("m_BreakEffect", m_BreakEffect);
		m_fPinOffset = overlay.ReadFloat("m_fPinOffset", m_fPinOffset);
	}
}
