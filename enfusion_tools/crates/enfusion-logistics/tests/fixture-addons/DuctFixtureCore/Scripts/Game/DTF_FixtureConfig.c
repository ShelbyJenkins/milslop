// Duct-tale live-suite fixture config class. Backs
// `Configs/DTF_FixtureConfig.conf`, which exists so the resource probes
// have a CONF target they own: build 24548213 routes
// `CONFResourceClass` through `BaseContainerTools.LoadContainer`, and no
// base-game `.conf` is a safe, disposable, re-registerable stand-in.
//
// Three plain scalars establish the baseline shape. The nested object and
// the object array exist for issue #86: this build changed how
// `ContainerJSONSerializer` emits `DataVarType.OBJECT` values, dropping
// the old class-name wrapper for non-array members while leaving array
// items direct. Proving that needs one of each with real content — an
// empty `{}` or `[]` cannot tell the two encodings apart.
//
// The live suite asserts `scripts_compiled`, so a syntax error here fails
// every campaign, not just the resource probes.

[BaseContainerProps()]
class DTF_FixtureNested
{
	[Attribute("nested-value", desc: "Nested marker string")]
	string m_sNestedLabel;

	[Attribute("3", desc: "Nested marker integer")]
	int m_iNestedValue;
}

[BaseContainerProps()]
class DTF_FixtureItem
{
	[Attribute("item", desc: "Item marker string")]
	string m_sItemName;

	[Attribute("0", desc: "Item marker integer")]
	int m_iItemIndex;
}

[BaseContainerProps(configRoot: true)]
class DTF_FixtureConfig
{
	[Attribute("duct-tale-fixture", desc: "Fixture marker string")]
	string m_sLabel;

	[Attribute("7", desc: "Fixture marker integer")]
	int m_iValue;

	[Attribute("0", desc: "Fixture marker flag")]
	bool m_bEnabled;

	[Attribute(desc: "Nested non-array object member — issue #86")]
	ref DTF_FixtureNested m_Nested;

	[Attribute(desc: "Object-array member — issue #86")]
	ref array<ref DTF_FixtureItem> m_aItems;
}
