[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Creates the selected test population on the authority; replicated prefabs supply client copies.")]
class NS_TestPopulationComponentClass : ScriptComponentClass {}

class NS_TestPopulationComponent : ScriptComponent
{
	[Attribute("", UIWidgets.ResourceNamePicker, "Body prefab.", "et")]
	protected ResourceName m_rPrefab;
	[Attribute("NS_Perf_", UIWidgets.EditBox, "Entity name prefix used by the measurement fixture.")]
	protected string m_sPrefix;
	[Attribute("1024", UIWidgets.EditBox, "Number of bodies.", params: "1 4096 1")]
	protected int m_iCount;
	[Attribute("32", UIWidgets.EditBox, "Grid columns.", params: "1 128 1")]
	protected int m_iColumns;
	[Attribute("1185.5 0.5 6853.5", UIWidgets.Coords, "First grid body's world position.")]
	protected vector m_vStart;
	[Attribute("3", UIWidgets.EditBox, "Grid spacing in metres.")]
	protected float m_fSpacing;
	[Attribute("0", UIWidgets.CheckBox, "Use the shared 999-body performance layout instead of a rectangular grid.")]
	protected bool m_bPerformanceLayout;
	protected bool m_bSpawned;

	bool IsSpawned() { return m_bSpawned; }

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode() && !Replication.IsClient())
			GetGame().GetCallqueue().CallLater(SpawnBodies, 0, false, owner);
	}

	protected void SpawnBodies(IEntity owner)
	{
		Resource resource = Resource.Load(m_rPrefab);
		if (!resource || !resource.IsValid() || m_iCount < 1 || m_iCount > 4096 || m_iColumns < 1)
		{
			Print("NS_TEST event=error reason=population_configuration", LogLevel.ERROR);
			return;
		}
		if (m_bPerformanceLayout)
			NS_PerformanceLayout.Configure();
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		for (int index = 0; index < m_iCount; index++)
		{
			int column = index % m_iColumns;
			int row = index / m_iColumns;
			params.Transform[3] = m_vStart + Vector(column * m_fSpacing, 0, row * m_fSpacing);
			if (m_bPerformanceLayout)
				params.Transform[3] = NS_PerformanceLayout.Position(index, m_iCount);
			IEntity body = GetGame().SpawnEntityPrefab(resource, owner.GetWorld(), params);
			if (!body)
			{
				Print("NS_TEST event=error reason=population_spawn_failed", LogLevel.ERROR);
				return;
			}
			body.SetName(m_sPrefix + index.ToString());
			NS_TestBodyNameComponent name = NS_TestBodyNameComponent.Cast(body.FindComponent(NS_TestBodyNameComponent));
			if (name)
				name.Assign(body.GetName());
		}
		m_bSpawned = true;
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(SpawnBodies);
		super.OnDelete(owner);
	}
}

[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Replicates the generated fixture name so client measurements find the same body.")]
class NS_TestBodyNameComponentClass : ScriptComponentClass {}

class NS_TestBodyNameComponent : ScriptComponent
{
	[RplProp(onRplName: "ApplyName")]
	protected string m_sName;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		ApplyName();
	}

	void Assign(string name)
	{
		m_sName = name;
		ApplyName();
		Replication.BumpMe();
	}

	protected void ApplyName()
	{
		if (!m_sName.IsEmpty())
			GetOwner().SetName(m_sName);
	}
}
