// Renders production identity colors without smoke-palette quantization.
// Stress mode measures generation without spawning presentation entities.

[ComponentEditorProps(category: "GameScripted/TastyWax/Testing", description: "Test-only identity color laboratory: issues generator colors onto a material-square sample grid")]
class TW_IdentityColorLaboratoryComponentClass : ScriptComponentClass
{
}

class TW_IdentityColorLaboratoryComponent : ScriptComponent
{
	protected static const int INITIALIZE_DELAY_MS = 250;
	protected static const int STRESS_LOG_INTERVAL = 500;
	protected static const int MAX_VISIBLE_SAMPLE_COUNT = 1024;

	[Attribute("{C643000000000108}Prefabs/Authoring/Parts/TW_PaletteSwatch.et", UIWidgets.ResourceNamePicker, "Material-swatch host prefab used for every grid cell.", "et", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected ResourceName m_rSamplePrefab;

	[Attribute("{C664000000000001}Materials/Palette/TW_PaletteSwatch.emat", UIWidgets.ResourceNamePicker, "Material used by generated sample squares.", "emat", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected ResourceName m_rSampleMaterial;

	[Attribute("5", UIWidgets.EditBox, "Half-size of each sample square in metres.", "0.1 100 0.1", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected float m_fSampleHalfExtent;

	[Attribute("0.05", UIWidgets.EditBox, "Height of the sample squares above the laboratory origin.", "0.001 10 0.001", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected float m_fSampleHeight;

	[Attribute("0.0", UIWidgets.Slider, "Generator saturation minimum.", "0 1 0.01", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected float m_fSaturationMinimum;

	[Attribute("1.0", UIWidgets.Slider, "Generator saturation maximum.", "0 1 0.01", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected float m_fSaturationMaximum;

	[Attribute("0.0", UIWidgets.Slider, "Generator brightness minimum.", "0 1 0.01", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected float m_fBrightnessMinimum;

	[Attribute("1.0", UIWidgets.Slider, "Generator brightness maximum.", "0 1 0.01", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected float m_fBrightnessMaximum;

	[Attribute("1", UIWidgets.CheckBox, "Issue one color per interval and paint it as a material square.", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected bool m_bVisualModeEnabled;

	[Attribute("1000", UIWidgets.EditBox, "Milliseconds between visual issuances.", "50 60000 50", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected int m_iIssuanceIntervalMs;

	[Attribute("100", UIWidgets.EditBox, "Samples to generate. The completed board stays visible for inspection.", "1 1024 1", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected int m_iVisibleSampleCount;

	[Attribute("10", UIWidgets.EditBox, "Grid columns.", "1 128 1", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected int m_iGridWidth;

	[Attribute("12", UIWidgets.EditBox, "Straight-line distance between adjacent sample origins.", "1 200 0.5", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected float m_fGridSpacing;

	[Attribute("112", UIWidgets.EditBox, "Maximum distance from the laboratory origin to a card edge on the local X axis. The layout automatically fits inside this half-width.", "1 1000 0.5", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected float m_fPlayAreaHalfWidth;

	[Attribute("112", UIWidgets.EditBox, "Maximum distance from the laboratory origin to a card edge on the local Z axis. The layout automatically fits inside this half-depth.", "1 1000 0.5", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected float m_fPlayAreaHalfDepth;

	[Attribute("0.5", UIWidgets.EditBox, "Preferred empty gap between adjacent card edges. The gap shrinks only when necessary to honor the play-area bounds.", "0 20 0.05", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected float m_fSampleGap;

	[Attribute("0", UIWidgets.CheckBox, "Request colors without spawning samples, to measure the generator alone.", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected bool m_bStressModeEnabled;

	[Attribute("5000", UIWidgets.EditBox, "Colors to request in stress mode.", "0 1000000 100", category: "Tasty Wax Test/Identity Color Laboratory")]
	protected int m_iStressIssuanceCount;

	// The authority publishes one transactional sample snapshot per issuance.
	// The revision is last so its callback observes the packed color and index
	// from the same replication update, including a late-join snapshot.
	[RplProp()]
	protected int m_iReplicatedPackedColor;

	[RplProp()]
	protected int m_iReplicatedIssuanceIndex = -1;

	[RplProp(onRplName: "OnVisualSampleReplicated")]
	protected int m_iReplicatedVisualRevision;

	protected IEntity m_Owner;
	protected RplComponent m_Replication;
	protected ref TW_IdentityColorGenerator m_Generator;
	protected ref array<IEntity> m_aSampleEntities = {};
	// Generated sample meshes are script-created resources; keeping the handle
	// per slot keeps each square's geometry alive alongside its entity.
	protected ref array<ref Resource> m_aSampleMeshes = {};
	protected bool m_bIsProxy;
	protected bool m_bLocalVisualApplyScheduled;
	protected int m_iLocallyAppliedVisualRevision = -1;
	protected int m_iIssuedCount;
	protected int m_iResolvedVisibleSampleCount = 1;
	protected int m_iResolvedGridColumns = 1;
	protected int m_iResolvedGridRows = 1;
	protected float m_fResolvedGridSpacing = 1;
	protected float m_fResolvedSampleHalfExtent = 0.1;
	// MeshObject requires native fixed arrays rather than dynamic array<>.
	protected vector m_aQuadVertices[4];
	protected float m_aQuadTextureCoordinates[8];
	protected int m_aQuadIndices[12];

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		ResolveVisualLayout();
		m_Replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_bIsProxy = m_Replication && m_Replication.IsProxy();
		if (!GetGame())
			return;

		// Proxies never construct a generator. They render only the authoritative
		// snapshot, and a delayed apply also covers initial late-join state.
		if (m_bIsProxy)
		{
			ScheduleLocalVisualApply();
			return;
		}

		if (!Replication.IsServer())
			return;

		GetGame().GetCallqueue().CallLater(
			Initialize,
			INITIALIZE_DELAY_MS,
			false
		);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(Initialize);
			GetGame().GetCallqueue().Remove(IssueVisualColor);
			GetGame().GetCallqueue().Remove(OnVisualSampleReplicated);
		}

		foreach (IEntity sample : m_aSampleEntities)
		{
			if (sample && !sample.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(sample);
		}
		m_aSampleEntities.Clear();
		m_aSampleMeshes.Clear();
		m_Generator = null;
		m_Replication = null;
		m_Owner = null;
		super.OnDelete(owner);
	}

	protected void Initialize()
	{
		if (!m_Owner || m_Owner.IsDeleted())
			return;

		TW_IdentityColorSettings settings = new TW_IdentityColorSettings();
		settings.SaturationMinimum = m_fSaturationMinimum;
		settings.SaturationMaximum = m_fSaturationMaximum;
		settings.BrightnessMinimum = m_fBrightnessMinimum;
		settings.BrightnessMaximum = m_fBrightnessMaximum;

		// The fixture builds its own generator so a tuning run never disturbs
		// the process-lifetime generator a real consumer owns.
		m_Generator = new TW_IdentityColorGenerator();
		if (!m_Generator.Initialize(settings))
		{
			PrintFormat(
				"TW_IDENTITY_COLOR_LAB event=initialization_failed reason=%1",
				m_Generator.GetInitializationError(),
				level: LogLevel.ERROR
			);
			return;
		}

		PrintFormat(
			"TW_IDENTITY_COLOR_LAB event=generator_built capacity=%1 constructionMs=%2",
			m_Generator.GetUniqueCandidateCount(),
			m_Generator.GetBuildDurationMs()
		);
		PrintFormat(
			"TW_IDENTITY_COLOR_LAB event=layout_resolved visible=%1 columns=%2 rows=%3 spacing=%4 cardHalfExtent=%5 playArea=%6x%7",
			m_iResolvedVisibleSampleCount,
			m_iResolvedGridColumns,
			m_iResolvedGridRows,
			m_fResolvedGridSpacing,
			m_fResolvedSampleHalfExtent,
			Math.Max(m_fPlayAreaHalfWidth, 1) * 2.0,
			Math.Max(m_fPlayAreaHalfDepth, 1) * 2.0
		);

		if (m_bStressModeEnabled)
			RunStressPass();

		if (m_bVisualModeEnabled)
		{
			// A headless authority deliberately continues issuing: graphical
			// peers own the presentation-only sample squares.
			GetGame().GetCallqueue().CallLater(
				IssueVisualColor,
				Math.Max(m_iIssuanceIntervalMs, 50),
				true
			);
		}
	}

	//------------------------------------------------------------------------
	// Visual mode
	//------------------------------------------------------------------------

	protected void IssueVisualColor()
	{
		if (m_iIssuedCount >= m_iResolvedVisibleSampleCount)
		{
			GetGame().GetCallqueue().Remove(IssueVisualColor);
			return;
		}
		if (!m_Generator || !m_Generator.IsInitialized())
			return;

		Color color = m_Generator.RequestColor();
		if (!color)
		{
			if (GetGame())
				GetGame().GetCallqueue().Remove(IssueVisualColor);

			PrintFormat(
				"TW_IDENTITY_COLOR_LAB event=request_failed issued=%1",
				m_iIssuedCount,
				level: LogLevel.ERROR
			);
			return;
		}

		int issuanceIndex = m_iIssuedCount;
		m_iIssuedCount++;

		m_iReplicatedPackedColor = color.PackToInt();
		m_iReplicatedIssuanceIndex = issuanceIndex;
		m_iReplicatedVisualRevision++;
		Replication.BumpMe();
		OnVisualSampleReplicated();

		int red;
		int green;
		int blue;
		TW_IdentityColorMath.UnpackSrgbBytes(
			m_iReplicatedPackedColor,
			red,
			green,
			blue
		);

		PrintFormat(
			"TW_IDENTITY_COLOR_LAB event=issued index=%1 rgb=%2,%3,%4 requestMs=%5 separation=%6 remaining=%7",
			issuanceIndex,
			red,
			green,
			blue,
			m_Generator.GetLastRequestDurationMs(),
			m_Generator.GetLastSelectedSeparation(),
			m_Generator.GetRemainingCandidateCount()
		);
		if (m_iIssuedCount >= m_iResolvedVisibleSampleCount)
			GetGame().GetCallqueue().Remove(IssueVisualColor);
	}

	protected void OnVisualSampleReplicated()
	{
		m_bLocalVisualApplyScheduled = false;
		if (System.IsConsoleApp()
			|| m_iReplicatedVisualRevision <= 0
			|| m_iReplicatedIssuanceIndex < 0
			|| m_iLocallyAppliedVisualRevision
				== m_iReplicatedVisualRevision)
		{
			return;
		}

		int red;
		int green;
		int blue;
		TW_IdentityColorMath.UnpackSrgbBytes(
			m_iReplicatedPackedColor,
			red,
			green,
			blue
		);
		ApplySample(m_iReplicatedIssuanceIndex, red, green, blue);
		m_iLocallyAppliedVisualRevision = m_iReplicatedVisualRevision;
	}

	protected void ScheduleLocalVisualApply()
	{
		if (m_bLocalVisualApplyScheduled || !GetGame())
			return;

		m_bLocalVisualApplyScheduled = true;
		GetGame().GetCallqueue().CallLater(
			OnVisualSampleReplicated,
			INITIALIZE_DELAY_MS,
			false
		);
	}

	protected void ApplySample(int slot, int red, int green, int blue)
	{
		if (slot < 0 || slot >= m_iResolvedVisibleSampleCount)
			return;

		while (m_aSampleEntities.Count() <= slot)
			m_aSampleEntities.Insert(null);
		while (m_aSampleMeshes.Count() <= slot)
			m_aSampleMeshes.Insert(null);

		IEntity sample = m_aSampleEntities[slot];
		if (!sample || sample.IsDeleted())
		{
			sample = SpawnSample(slot);
			if (!sample)
				return;

			m_aSampleEntities[slot] = sample;
		}

		ParametricMaterialInstanceComponent materialInstance =
			ParametricMaterialInstanceComponent.Cast(
				sample.FindComponent(ParametricMaterialInstanceComponent)
			);
		if (materialInstance)
			// Identity codes are sRGB; material albedo uses linear RGB.
			materialInstance.SetColor(
				Color.FromSRGBA(red, green, blue, 255).PackToInt()
			);
	}

	protected IEntity SpawnSample(int slot)
	{
		if (m_rSamplePrefab.IsEmpty())
			return null;

		Resource sampleResource = Resource.Load(m_rSamplePrefab);
		if (!sampleResource || !sampleResource.IsValid())
		{
			PrintFormat(
				"TW_IDENTITY_COLOR_LAB event=sample_prefab_invalid prefab=%1",
				m_rSamplePrefab,
				level: LogLevel.ERROR
			);
			return null;
		}

		int column = slot % m_iResolvedGridColumns;
		int row = slot / m_iResolvedGridColumns;
		int firstSlotInRow = row * m_iResolvedGridColumns;
		int cardsInRow = Math.Min(m_iResolvedGridColumns,
			m_iResolvedVisibleSampleCount - firstSlotInRow);
		float centeredColumn = column - (cardsInRow - 1) * 0.5;
		float centeredRow = row - (m_iResolvedGridRows - 1) * 0.5;

		vector transform[4];
		Math3D.MatrixIdentity4(transform);
		transform[3] = Vector(
			centeredColumn * m_fResolvedGridSpacing,
			0,
			centeredRow * m_fResolvedGridSpacing
		);

		EntitySpawnParams spawnParams = new EntitySpawnParams();
		spawnParams.Parent = m_Owner;
		spawnParams.TransformMode = ETransformMode.LOCAL;
		spawnParams.Transform = transform;

		// Samples are presentation-only children. Every graphical peer creates
		// its own local copy from the replicated color snapshot; the authority
		// never replicates a sample entity per grid cell.
		IEntity sample = GetGame().SpawnEntityPrefabLocal(
			sampleResource,
			m_Owner.GetWorld(),
			spawnParams
		);
		if (!sample)
			return null;

		Resource mesh = BuildSampleMesh(sample);
		if (!mesh || !mesh.IsValid())
		{
			SCR_EntityHelper.DeleteEntityAndChildren(sample);
			PrintFormat(
				"TW_IDENTITY_COLOR_LAB event=sample_mesh_failed material=%1",
				m_rSampleMaterial,
				level: LogLevel.ERROR
			);
			return null;
		}

		m_aSampleMeshes[slot] = mesh;
		return sample;
	}

	// One flat square per sample, built the same way the palette editor's
	// color wheel builds its material-colored geometry. Both windings keep the
	// square legible from above and below without relying on material culling.
	protected Resource BuildSampleMesh(notnull IEntity sample)
	{
		float halfExtent = m_fResolvedSampleHalfExtent;
		float height = Math.Max(m_fSampleHeight, 0.001);
		m_aQuadVertices[0] = Vector(-halfExtent, height, -halfExtent);
		m_aQuadVertices[1] = Vector(halfExtent, height, -halfExtent);
		m_aQuadVertices[2] = Vector(halfExtent, height, halfExtent);
		m_aQuadVertices[3] = Vector(-halfExtent, height, halfExtent);
		m_aQuadTextureCoordinates[0] = 0;
		m_aQuadTextureCoordinates[1] = 0;
		m_aQuadTextureCoordinates[2] = 1;
		m_aQuadTextureCoordinates[3] = 0;
		m_aQuadTextureCoordinates[4] = 1;
		m_aQuadTextureCoordinates[5] = 1;
		m_aQuadTextureCoordinates[6] = 0;
		m_aQuadTextureCoordinates[7] = 1;
		m_aQuadIndices[0] = 0;
		m_aQuadIndices[1] = 2;
		m_aQuadIndices[2] = 1;
		m_aQuadIndices[3] = 0;
		m_aQuadIndices[4] = 3;
		m_aQuadIndices[5] = 2;
		m_aQuadIndices[6] = 0;
		m_aQuadIndices[7] = 1;
		m_aQuadIndices[8] = 2;
		m_aQuadIndices[9] = 0;
		m_aQuadIndices[10] = 2;
		m_aQuadIndices[11] = 3;

		int surfaceVertexCounts[1];
		surfaceVertexCounts[0] = 4;
		int surfaceIndexCounts[1];
		surfaceIndexCounts[0] = 12;
		string materials[1];
		materials[0] = m_rSampleMaterial;
		Resource meshResource = MeshObject.Create(1, surfaceVertexCounts,
			surfaceIndexCounts, materials, MeshObjectFlags.UPDATE_BOUNDBOX);
		if (!meshResource || !meshResource.IsValid())
			return null;
		MeshObject meshObject = meshResource.GetResource().ToMeshObject();
		if (!meshObject)
			return null;
		meshObject.UpdateVerts(0, m_aQuadVertices, m_aQuadTextureCoordinates);
		meshObject.UpdateIndices(0, m_aQuadIndices);
		sample.SetObject(meshObject, "");
		if (sample.GetVObject())
			sample.SetVComponentFlags(VCFlags.DYNAMICBBOX | VCFlags.NOFILTER);
		sample.SetFlags(EntityFlags.UPDATE_LINK);
		sample.Update();
		return meshResource;
	}

	// The requested dimensions are preferences. Resolve one square cell pitch
	// that fits every visible slot inside both authored play-area axes, then
	// shrink the cards (and finally their gap) as needed. Centering each row
	// keeps a partially populated final row inside the same bounds.
	protected void ResolveVisualLayout()
	{
		m_iResolvedVisibleSampleCount = Math.Clamp(m_iVisibleSampleCount, 1,
			MAX_VISIBLE_SAMPLE_COUNT);
		m_iResolvedGridColumns = Math.Clamp(m_iGridWidth, 1,
			m_iResolvedVisibleSampleCount);
		m_iResolvedGridRows = Math.Ceil(m_iResolvedVisibleSampleCount
			/ (float)m_iResolvedGridColumns);

		float playAreaWidth = Math.Max(m_fPlayAreaHalfWidth, 1) * 2.0;
		float playAreaDepth = Math.Max(m_fPlayAreaHalfDepth, 1) * 2.0;
		float maximumHorizontalSpacing = playAreaWidth
			/ m_iResolvedGridColumns;
		float maximumVerticalSpacing = playAreaDepth
			/ m_iResolvedGridRows;
		m_fResolvedGridSpacing = Math.Min(Math.Max(m_fGridSpacing, 0.01),
			Math.Min(maximumHorizontalSpacing, maximumVerticalSpacing));

		float safeGap = Math.Clamp(m_fSampleGap, 0,
			m_fResolvedGridSpacing * 0.9);
		float maximumHalfExtent = (m_fResolvedGridSpacing - safeGap) * 0.5;
		m_fResolvedSampleHalfExtent = Math.Min(
			Math.Max(m_fSampleHalfExtent, 0.001),
			maximumHalfExtent
		);
	}

	//------------------------------------------------------------------------
	// Stress mode
	//------------------------------------------------------------------------

	// Time only generator calls, excluding rendering and progress logging.
	protected void RunStressPass()
	{
		int requestCount = m_iStressIssuanceCount;
		if (requestCount <= 0)
			return;

		int completedRequests;
		int totalRequestMs;
		int maximumRequestMs;

		for (int request = 0; request < requestCount; request++)
		{
			int requestStart = System.GetTickCount();
			Color color = m_Generator.RequestColor();
			int requestMs = System.GetTickCount() - requestStart;
			if (!color)
			{
				PrintFormat(
					"TW_IDENTITY_COLOR_LAB event=stress_request_failed completed=%1 requested=%2",
					completedRequests,
					requestCount,
					level: LogLevel.ERROR
				);
				break;
			}

			completedRequests++;
			totalRequestMs += requestMs;
			if (requestMs > maximumRequestMs)
				maximumRequestMs = requestMs;

			if (completedRequests % STRESS_LOG_INTERVAL != 0
				&& completedRequests != requestCount)
				continue;

			float progressAverageUs =
				totalRequestMs * 1000.0 / Math.Max(completedRequests, 1);

			PrintFormat(
				"TW_IDENTITY_COLOR_LAB event=stress_progress issued=%1 completed=%2 totalRequestMs=%3 averageUsPerRequest=%4 maximumRequestMs=%5 separation=%6 remaining=%7",
				m_Generator.GetIssuedColorCount(),
				completedRequests,
				totalRequestMs,
				progressAverageUs,
				maximumRequestMs,
				m_Generator.GetLastSelectedSeparation(),
				m_Generator.GetRemainingCandidateCount()
			);
		}

		float finalAverageUs =
			totalRequestMs * 1000.0 / Math.Max(completedRequests, 1);

		PrintFormat(
			"TW_IDENTITY_COLOR_LAB event=stress_complete requested=%1 completed=%2 issued=%3 totalRequestMs=%4 averageUsPerRequest=%5 maximumRequestMs=%6 remaining=%7",
			requestCount,
			completedRequests,
			m_Generator.GetIssuedColorCount(),
			totalRequestMs,
			finalAverageUs,
			maximumRequestMs,
			m_Generator.GetRemainingCandidateCount()
		);
	}
}
