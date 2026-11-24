[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Path zone geometry: how far the walls and their outer walls stand from the authored open line, and how close they may come where two stretches of it near each other.")]
class RV_PathZoneConfigurationComponentClass : ScriptComponentClass {}

class RV_PathZoneConfigurationComponent : ScriptComponent
{
	[Attribute("50", UIWidgets.EditBox, "Distance in metres from the line to each wall. The ends are flat walls across the first and last points.", "1 5000 1", category: "RainbowVeil/Path")]
	protected float m_fHalfWidth;

	[Attribute("10", UIWidgets.EditBox, "Where two stretches of the line come close, their outer walls move in first. Once those stand at Minimum Outer Wall Offset, each wall pulls in as well. A stretch left narrower than this many metres either side of the line stops the zone from loading. A value above Half Width counts as Half Width.", "1 5000 1", category: "RainbowVeil/Path")]
	protected float m_fMinimumHalfWidth;

	[Attribute("10", UIWidgets.EditBox, "Distance in metres from each wall out to its outer wall. On a path zone this replaces Outer Bounds. Where two stretches leave less room, their outer walls stand 0.1 m apart in the middle and closer to their walls than this.", "0.5 5000 0.5", category: "RainbowVeil/Path")]
	protected float m_fOuterWallOffset;

	[Attribute("2", UIWidgets.EditBox, "The closest an outer wall may stand to its wall where two stretches come near each other. Where this does not fit, the walls pull in to make room for it. A value above Outer Wall Offset counts as Outer Wall Offset.", "0.5 5000 0.5", category: "RainbowVeil/Path")]
	protected float m_fMinimumOuterWallOffset;

	float GetHalfWidth() { return m_fHalfWidth; }
	float GetMinimumHalfWidth() { return m_fMinimumHalfWidth; }
	float GetOuterWallOffset() { return m_fOuterWallOffset; }
	float GetMinimumOuterWallOffset() { return Math.Min(m_fMinimumOuterWallOffset, m_fOuterWallOffset); }
}
