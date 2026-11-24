class RV_RGBGroundLineMaterialComponentClass : ScriptComponentClass {}

class RV_RGBGroundLineMaterialComponent : ScriptComponent
{
	vector m_vColor = "1 1 1";
	float m_fOpacity = 0.75;
}

// Colour uses U; the one-pixel-wide opacity texture uses V and its authored
// mip levels. Changing the colour cycle does not rescale the fade texture.
class RV_RGBGroundLineMesh
{
	protected ref Resource m_SurfacePrefab;
	protected vector m_vColor;
	protected float m_fOpacity;
	protected BaseWorld m_World;
	protected ref array<IEntity> m_aSurfaces = {};
	protected ref array<ref Resource> m_aMeshes = {};
	protected vector m_aVertices[1024];
	protected float m_aUV[2048];
	protected int m_aIndices[1536];
	protected int m_iVertexCount;
	protected int m_iIndexCount;
	protected vector m_vOrigin;
	protected float m_fHueOffset;
	protected float m_fFadeV;
	protected int m_iLOD;
	protected bool m_bFailed;

	bool Initialize(IEntity owner, TW_StaticSmokeHueRing ring, RV_RGBGroundLineSettings settings)
	{
		m_World = owner.GetWorld();
		m_fFadeV = 0.25 / Math.Clamp(settings.m_fFadeRange, 0.25, 10);
		m_iLOD = Math.ClampInt(settings.m_eNearestLOD, RV_ERGBGroundLineLOD.LOD0, RV_ERGBGroundLineLOD.LOD2);
		TW_StaticSmokePaletteCatalog catalog = ring.GetCatalog();
		int resourceIndex = ring.GetResourceIndex(0);
		int saturation = catalog.GetSaturationPercent(resourceIndex);
		float value = catalog.GetValuePercent(resourceIndex) / 100.0;
		m_vColor = Vector(value, value, value);
		m_fOpacity = 1 - Math.Clamp(settings.m_fTransparency, 0, 1);
		// Each eight-texel band contains the six hue intervals and a red gutter.
		m_fHueOffset = (saturation * 8 + 0.5) / 1024.0;
		m_SurfacePrefab = Resource.Load("{3D7B8F2597EC4C06}Prefabs/Presentation/RV_RGBGroundLineSurface.et");
		return m_SurfacePrefab && m_SurfacePrefab.IsValid();
	}

	void AddSegment(vector leftA, vector rightA, vector leftB, vector rightB, vector height,
		float phaseA, float phaseB, bool capStart, bool capEnd)
	{
		float difference = phaseB - phaseA;
		phaseA -= Math.Floor(phaseA);
		phaseB -= Math.Floor(phaseB);
		// Undersampled cycles retain their endpoint hues without generating every
		// intervening turn. Each anchor segment needs at most two sections.
		if (difference > 1)
		{
			difference = phaseB - phaseA;
			if (difference < 0) difference++;
		}
		else if (difference < -1)
		{
			difference = phaseB - phaseA;
			if (difference > 0) difference--;
		}
		phaseB = phaseA + difference;
		if (Math.AbsFloat(difference) < 0.000001)
		{
			float phase = phaseA - Math.Floor(phaseA);
			AddSection(leftA, rightA, leftB, rightB, height, phase, phase);
		}
		else
		{
			// Split at hue wraps so interpolation stays inside the selected S band.
			int firstCycle = Math.Floor(Math.Min(phaseA, phaseB));
			int lastCycle = Math.Floor(Math.Max(phaseA, phaseB));
			for (int cycle = firstCycle; cycle <= lastCycle; cycle++)
			{
				float t0 = Math.Clamp((cycle - phaseA) / difference, 0, 1);
				float t1 = Math.Clamp((cycle + 1 - phaseA) / difference, 0, 1);
				float start = Math.Min(t0, t1);
				float end = Math.Max(t0, t1);
				if (end - start < 0.000001)
					continue;
				AddSection(leftA + (leftB - leftA) * start, rightA + (rightB - rightA) * start,
					leftA + (leftB - leftA) * end, rightA + (rightB - rightA) * end, height,
					Math.Clamp(phaseA + difference * start - cycle, 0, 1),
					Math.Clamp(phaseA + difference * end - cycle, 0, 1));
			}
		}
		if (height[1] <= 0 || m_iLOD == RV_ERGBGroundLineLOD.LOD2)
			return;
		if (capStart)
		{
			float uStart = HueU(phaseA - Math.Floor(phaseA));
			AddQuad(leftA, rightA, rightA + height, leftA + height,
				Vector(uStart, 0, 0), Vector(uStart, m_fFadeV, 0), Vector(uStart, m_fFadeV, 0), Vector(uStart, 0, 0));
		}
		if (capEnd)
		{
			float uEnd = HueU(phaseB - Math.Floor(phaseB));
			AddQuad(leftB, rightB, rightB + height, leftB + height,
				Vector(uEnd, 0, 0), Vector(uEnd, m_fFadeV, 0), Vector(uEnd, m_fFadeV, 0), Vector(uEnd, 0, 0));
		}
	}

	protected float HueU(float phase)
	{
		return m_fHueOffset + phase * (6.0 / 1024.0);
	}

	protected void AddSection(vector leftA, vector rightA, vector leftB, vector rightB, vector height,
		float phaseA, float phaseB)
	{
		float uA = HueU(phaseA);
		float uB = HueU(phaseB);
		vector uvA = Vector(uA, 0, 0);
		vector uvB = Vector(uB, 0, 0);
		vector uvAcrossA = Vector(uA, m_fFadeV, 0);
		vector uvAcrossB = Vector(uB, m_fFadeV, 0);
		AddQuad(leftA + height, rightA + height, rightB + height, leftB + height,
			uvA, uvAcrossA, uvAcrossB, uvB);
		if (height[1] <= 0 || m_iLOD == RV_ERGBGroundLineLOD.LOD2)
			return;
		float sideV = Math.Min(m_fFadeV * height[1] / Math.Max(vector.Distance(leftA, rightA), 0.01), 1);
		vector uvTopA = Vector(uA, sideV, 0);
		vector uvTopB = Vector(uB, sideV, 0);
		AddQuad(leftA, leftB, leftB + height, leftA + height, uvA, uvB, uvTopB, uvTopA);
		AddQuad(rightA, rightB, rightB + height, rightA + height, uvA, uvB, uvTopB, uvTopA);
		if (m_iLOD == RV_ERGBGroundLineLOD.LOD0)
			AddQuad(leftA, rightA, rightB, leftB, uvA, uvAcrossA, uvAcrossB, uvB);
	}

	protected void AddQuad(vector a, vector b, vector c, vector d, vector uvA, vector uvB, vector uvC, vector uvD)
	{
		if (m_bFailed || (m_iVertexCount == 1024 && !Flush()))
			return;
		if (m_iVertexCount == 0)
			m_vOrigin = a;
		int start = m_iVertexCount;
		AddVertex(a, uvA);
		AddVertex(b, uvB);
		AddVertex(c, uvC);
		AddVertex(d, uvD);
		m_aIndices[m_iIndexCount++] = start;
		m_aIndices[m_iIndexCount++] = start + 1;
		m_aIndices[m_iIndexCount++] = start + 2;
		m_aIndices[m_iIndexCount++] = start;
		m_aIndices[m_iIndexCount++] = start + 2;
		m_aIndices[m_iIndexCount++] = start + 3;
	}

	protected void AddVertex(vector position, vector uv)
	{
		m_aVertices[m_iVertexCount] = position - m_vOrigin;
		m_aUV[m_iVertexCount * 2] = uv[0];
		m_aUV[m_iVertexCount * 2 + 1] = uv[1];
		m_iVertexCount++;
	}

	bool Finish()
	{
		return !m_bFailed && Flush();
	}

	protected bool Flush()
	{
		if (m_iVertexCount == 0)
			return true;
		int vertexCounts[1]; vertexCounts[0] = m_iVertexCount;
		int indexCounts[1]; indexCounts[0] = m_iIndexCount;
		string materials[1]; materials[0] = "{8B625D3914C647EA}Materials/RainbowVeil/RV_RGBGroundLine.emat";
		Resource resource = MeshObject.Create(1, vertexCounts, indexCounts, materials, MeshObjectFlags.UPDATE_BOUNDBOX);
		if (!resource || !resource.IsValid())
		{
			m_bFailed = true;
			return false;
		}
		MeshObject mesh = resource.GetResource().ToMeshObject();
		mesh.UpdateVerts(0, m_aVertices, m_aUV);
		mesh.UpdateIndices(0, m_aIndices);
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(spawn.Transform);
		spawn.Transform[3] = m_vOrigin;
		IEntity surface = GetGame().SpawnEntityPrefab(m_SurfacePrefab, m_World, spawn);
		if (!surface)
		{
			m_bFailed = true;
			return false;
		}
		RV_RGBGroundLineMaterialComponent instance = RV_RGBGroundLineMaterialComponent.Cast(surface.FindComponent(RV_RGBGroundLineMaterialComponent));
		if (!instance)
		{
			delete surface;
			m_bFailed = true;
			return false;
		}
		instance.m_vColor = m_vColor;
		instance.m_fOpacity = m_fOpacity;
		surface.SetObject(mesh, "");
		surface.SetVComponentFlags(VCFlags.DYNAMICBBOX | VCFlags.NOSHADOW);
		surface.SetFlags(EntityFlags.VISIBLE | EntityFlags.SET_RENDERED);
		surface.Update();
		m_aSurfaces.Insert(surface);
		m_aMeshes.Insert(resource);
		m_iVertexCount = 0;
		m_iIndexCount = 0;
		return true;
	}

	void ~RV_RGBGroundLineMesh()
	{
		foreach (IEntity surface : m_aSurfaces)
		{
			if (surface)
				delete surface;
		}
		m_aSurfaces.Clear();
		m_aMeshes.Clear();
	}
}
