[ComponentEditorProps(category: "GameScripted/ArmaArcade", description: "Replicates one OPZO-retained identity color onto a warm-up garment material.")]
class AA_WarmupGarmentColorComponentClass : ScriptComponentClass
{
}

class AA_WarmupGarmentColorComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Tint only materials referencing m_vFabricColor; preserve lace and buttons.", category: "Warm-up")]
	protected bool m_bFabricMaterialOnly;

	// Referenced by the shirt fabric's EMAT. Lace and button materials have no
	// reference, so they retain their authored colors on each garment instance.
	vector m_vFabricColor = "1 1 1";

	[RplProp()]
	protected bool m_bColorAssigned;

	// The callback lives on the final field so proxies consume assigned+color as
	// one replicated transaction.
	[RplProp(onRplName: "OnColorReplicated")]
	protected int m_iPackedColor;

	protected IEntity m_Owner;
	protected RplComponent m_Replication;
	protected ParametricMaterialInstanceComponent m_MaterialInstance;
	protected bool m_bIsProxy;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		m_Replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_MaterialInstance = ParametricMaterialInstanceComponent.Cast(
			owner.FindComponent(ParametricMaterialInstanceComponent)
		);
		m_bIsProxy = m_Replication && m_Replication.IsProxy();
		if (m_bColorAssigned)
			ApplyColor();
	}

	override void OnDelete(IEntity owner)
	{
		m_MaterialInstance = null;
		m_Replication = null;
		m_Owner = null;
		super.OnDelete(owner);
	}

	// Authority-only. The warm-up integration supplies OPZO's opaque packed
	// value; this component does not generate or reinterpret it.
	bool SetPackedColor(int packedColor)
	{
		if (m_bIsProxy || !m_Owner || m_Owner.IsDeleted()
			|| !m_Replication || !ResolveMaterialInstance())
		{
			return false;
		}

		bool changed = !m_bColorAssigned || m_iPackedColor != packedColor;
		m_bColorAssigned = true;
		m_iPackedColor = packedColor;
		ApplyColor();
		if (changed)
			Replication.BumpMe();
		return true;
	}

	bool TryGetPackedColor(out int packedColor)
	{
		packedColor = 0;
		if (!m_bColorAssigned)
			return false;

		packedColor = m_iPackedColor;
		return true;
	}

	protected void OnColorReplicated()
	{
		ApplyColor();
	}

	protected bool ResolveMaterialInstance()
	{
		if (m_bFabricMaterialOnly)
			return m_Owner != null;

		if (!m_MaterialInstance && m_Owner)
		{
			m_MaterialInstance = ParametricMaterialInstanceComponent.Cast(
				m_Owner.FindComponent(ParametricMaterialInstanceComponent)
			);
		}
		return m_MaterialInstance != null;
	}

	protected void ApplyColor()
	{
		if (!m_bColorAssigned || !ResolveMaterialInstance())
			return;

		if (m_bFabricMaterialOnly)
		{
			Color color = Color.FromInt(m_iPackedColor);
			m_vFabricColor = Vector(color.R(), color.G(), color.B());
			return;
		}

		m_MaterialInstance.SetColor(m_iPackedColor);
	}
}
