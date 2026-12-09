[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Mooring controls shared by the runtime and scenario configurators.")]
class PM_MooringSettingsComponentClass : ScriptComponentClass {}

//! Data-only component: placing it on a configurator starts no simulation.
class PM_MooringSettingsComponent : ScriptComponent
{
	[Attribute("0.3", UIWidgets.EditBox, "Extra cable length for permanent moorings and Manual cables, in metres. Operated Auto Terrain boat anchors use Surface Slack instead. Negative preloads tension. Ocean water reference uses the level body at Reference Height Above Water; rivers and dry ground use its settled pose.", category: "Cable")]
	protected float m_fSlack;

	[Attribute("300000", UIWidgets.EditBox, "Tension per metre of stretch, in N/m. Operated Auto Terrain boat anchors measure horizontal extension beyond Surface Slack; other cables measure extension along their 3D span.", params: "0 inf", category: "Cable")]
	protected float m_fStiffness;

	[Attribute("150000", UIWidgets.EditBox, "Tension per metre per second of stretching speed, in N s/m. Operated Auto Terrain boat anchors use radial horizontal speed; other cables use speed along their 3D span.", params: "0 inf", category: "Cable")]
	protected float m_fDamping;

	[Attribute("0", UIWidgets.CheckBox, "Fix ocean cables from a level still-water pose. Permanent ocean moorings capture startup position/heading; boat anchors capture each deployment without moving the boat. Rivers, dry ground and fasteners use the settled pose.", category: "Reference")]
	protected bool m_bUseWaterLevelReference;

	[Attribute("0", UIWidgets.EditBox, "Model origin height above still ocean water in the level reference pose, in metres. Use the body's floating height, excluding fitting height and animated waves. Requires Use Water Level Reference.", category: "Reference")]
	protected float m_fReferenceHeightAboveWater;

	[Attribute("5", UIWidgets.EditBox, "Delay before fixing endpoints and applying forces, in seconds. Boat anchors wait after Lower completes and capture their datum after this delay; permanent ocean moorings retain the startup datum.", params: "0 inf", category: "Reference")]
	protected float m_fSettleTime;

	[Attribute("0.05", UIWidgets.EditBox, "Cable breaking extension/rest-length ratio; 0.05 means 5 percent. Zero disables strain breaking. Fasteners use their own Fastener Break Stretch.", params: "0 inf", category: "Breaking")]
	protected float m_fBreakStrain;

	[Attribute("0", UIWidgets.EditBox, "Maximum cable tension, in newtons. Excess load snaps the cable with a capped final impulse. Zero disables this limit; strain and mount failure still apply. Fasteners use their own limits.", params: "0 inf", category: "Breaking")]
	protected float m_fBreakTension;

	[Attribute("0", UIWidgets.EditBox, "Percent of original strain strength added to surviving cables when another cable snaps. One Min/Max draw per snap, added to all survivors. Negative weakens; positive strengthens. Changes add, never compound. Both zero disables adjustment; fasteners are excluded.", category: "Breaking")]
	protected float m_fSnapStrengthChangeMinPercent;

	[Attribute("0", UIWidgets.EditBox, "Maximum strain-strength change per snap; reversed Min/Max is accepted. A cumulative -100 percent leaves zero stretch allowance. Broken cables receive no changes; reset preserves existing changes. Break Strain zero still disables strain breaking.", category: "Breaking")]
	protected float m_fSnapStrengthChangeMaxPercent;

	[Attribute("0.03", UIWidgets.EditBox, "Failure rate per second near zero mount health, at reference tension. Half health gives one quarter of this rate. Zero disables random fatigue; a destroyed mount always releases its cable.", params: "0 inf", category: "Breaking")]
	protected float m_fDamagedMountSnapRate;

	[Attribute("150000", UIWidgets.EditBox, "Tension in newtons giving 1x mount failure rate. Load scales linearly up to 4x; slack cables have no fatigue.", params: "1 inf", category: "Breaking")]
	protected float m_fDamageReferenceTension;

	[Attribute("{414E3FE6D0716400}Prefabs/Rope/PM_MooringRopeAnchor.et", UIWidgets.ResourceNamePicker, "Local cable visual. Must carry PhysicsRopeComponent and no RplComponent. Follows the endpoint, pins to the mouth and releases on snap. Empty draws no ropes.", "et", category: "Visuals")]
	protected ResourceName m_RopeAnchorPrefab;

	[Attribute("", UIWidgets.ResourceNamePicker, "Cable material for segments and fillers; hardware is unaffected. Empty uses prefab materials, or a mooring mate's explicit material. Conflicting moorings use the Tie off initiator; Start Tied prefers the moving end, then the first replicated ID in lexical order.", "emat", category: "Visuals")]
	protected ResourceName m_CableMaterial;

	[Attribute("30", UIWidgets.EditBox, "Seconds a snapped rope hangs from its anchor before it is deleted. Zero keeps it until the body is deleted.", params: "0 inf", category: "Visuals")]
	protected float m_fSnappedRopeLinger;

	[Attribute("", UIWidgets.Object, "Particle and sound played at the mouth when a line snaps. Unset plays none.", category: "Effects")]
	protected ref PM_BreakEffect m_SnapEffect;

	[Attribute("0", UIWidgets.CheckBox, "Log every line's stretch and tension once a second.", category: "Diagnostics")]
	protected bool m_bLogLines;

	//! Copies resolved values into this instance without changing any prefab source.
	void ApplySettings(PM_SettingsOverlay overlay)
	{
		m_fSlack = overlay.ReadFloat("m_fSlack", m_fSlack);
		m_fStiffness = overlay.ReadFloat("m_fStiffness", m_fStiffness);
		m_fDamping = overlay.ReadFloat("m_fDamping", m_fDamping);
		m_bUseWaterLevelReference = overlay.ReadBool("m_bUseWaterLevelReference", m_bUseWaterLevelReference);
		m_fReferenceHeightAboveWater = overlay.ReadFloat("m_fReferenceHeightAboveWater", m_fReferenceHeightAboveWater);
		m_fSettleTime = overlay.ReadFloat("m_fSettleTime", m_fSettleTime);
		m_fBreakStrain = overlay.ReadFloat("m_fBreakStrain", m_fBreakStrain);
		m_fBreakTension = overlay.ReadFloat("m_fBreakTension", m_fBreakTension);
		m_fSnapStrengthChangeMinPercent = overlay.ReadFloat("m_fSnapStrengthChangeMinPercent", m_fSnapStrengthChangeMinPercent);
		m_fSnapStrengthChangeMaxPercent = overlay.ReadFloat("m_fSnapStrengthChangeMaxPercent", m_fSnapStrengthChangeMaxPercent);
		m_fDamagedMountSnapRate = overlay.ReadFloat("m_fDamagedMountSnapRate", m_fDamagedMountSnapRate);
		m_fDamageReferenceTension = overlay.ReadFloat("m_fDamageReferenceTension", m_fDamageReferenceTension);
		m_RopeAnchorPrefab = overlay.ReadResource("m_RopeAnchorPrefab", m_RopeAnchorPrefab);
		m_CableMaterial = overlay.ReadResource("m_CableMaterial", m_CableMaterial);
		m_fSnappedRopeLinger = overlay.ReadFloat("m_fSnappedRopeLinger", m_fSnappedRopeLinger);
		m_SnapEffect = overlay.ReadEffect("m_SnapEffect", m_SnapEffect);
		m_bLogLines = overlay.ReadBool("m_bLogLines", m_bLogLines);
	}
}
