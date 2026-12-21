[BaseContainerProps()]
class DTF_AlternateNested : DTF_FixtureNested {}
[BaseContainerProps()]
class DTF_AlternateItem : DTF_FixtureItem {}

class DTF_PropertyFixtureComponentClass : ScriptComponentClass {}

class DTF_PropertyFixtureComponent : ScriptComponent
{
	[Attribute()]
	string m_sLabel;

	[Attribute()]
	ref DTF_FixtureNested m_Nested;

	[Attribute()]
	ref array<ref DTF_FixtureItem> m_aItems;
}
