// Keep large mesh buffers off Enforce's 80 KB method stack.
class ST_SurfaceTextMeshBuffers
{
	static const int MAX_GLYPHS = 2048;
	vector m_Vertices[MAX_GLYPHS * 4];
	float m_UV[MAX_GLYPHS * 8];
	int m_Indices[MAX_GLYPHS * 6];
	int m_Count;
	int m_Page;
	int m_Columns = 64;
	bool m_SurfaceSpray;
	ref array<string> m_Materials;
}

class ST_SurfaceTextReceiver
{
	IEntity m_Entity;
	VObject m_Object;
	vector m_Min, m_Max;
	ref array<Decal> m_Decals = {};
	int m_SprayCount;

	bool UpdateBounds(IEntity label)
	{
		vector mins, maxs, transform[4];
		m_Entity.GetWorldBounds(mins, maxs);
		label.GetWorldTransform(transform);
		vector center = label.CoordToLocal((mins + maxs) * 0.5);
		vector half = (maxs - mins) * 0.5;
		vector extent;
		for (int axis = 0; axis < 3; axis++)
		{
			vector basis = transform[axis];
			vector absolute = Vector(Math.AbsFloat(basis[0]), Math.AbsFloat(basis[1]), Math.AbsFloat(basis[2]));
			extent[axis] = vector.Dot(half, absolute) / basis.LengthSq();
		}
		mins = center - extent;
		maxs = center + extent;
		if (mins == m_Min && maxs == m_Max) return false;
		m_Min = mins;
		m_Max = maxs;
		return true;
	}

	void Clear(World world)
	{
		foreach (Decal decal : m_Decals)
			if (decal) world.RemoveDecal(decal);
		m_Decals.Clear();
		m_SprayCount = 0;
	}
}

[ComponentEditorProps(category: "GameScripted/Surface Text", description: "Editable text on a flat plane or projected onto nearby geometry. Faces local -Z; projects into local +Z.")]
class ST_SurfaceTextComponentClass : ScriptComponentClass {}

class ST_SurfaceTextComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.ComboBox, "Flat keeps the label's own plane. Projected Paint applies the letters to geometry within Projection Depth.", "", {ParamEnum("Flat", "0"), ParamEnum("Projected Paint", "1")}, category: "Surface Text")]
	protected int m_iSurfaceMode;

	[Attribute("0.5", UIWidgets.EditBox, "Projected Paint only: total depth in metres, centered on the label plane. Keep it just deep enough to cover the intended surface. Paint projects into local +Z.", "0.01 10", category: "Surface Text")]
	protected float m_fProjectionDepth;

	[Attribute("0", UIWidgets.CheckBox, "Project only onto the nearest parent mesh. Use for paint attached to a moving part.", category: "Surface Text")]
	protected bool m_bParentMeshOnly;

	[Attribute("0", UIWidgets.ComboBox, "High uses 512-pixel cells for large or close-up basic Latin/Cyrillic lettering, digits, arrows and blocks. Other characters retain Standard detail. Loads only the High pages used by this label.", "", {ParamEnum("Standard", "0"), ParamEnum("High", "1")}, category: "Surface Text")]
	protected int m_iDetail;

	[Attribute("SURFACE TEXT", UIWidgets.EditBoxMultiline, "Words painted on the surface. Supports line breaks and up to 2048 visible characters.", category: "Surface Text")]
	protected string m_sText;

	[Attribute("1 1 1 1", UIWidgets.ColorPicker, "Text color. Used when Hex Color is blank.", category: "Surface Text")]
	protected ref Color m_Color;

	[Attribute("", UIWidgets.EditBox, "Optional sRGB #RRGGBB or #RRGGBBAA override. Blank uses the color picker.", category: "Surface Text")]
	protected string m_sHexColor;

	[Attribute("0", UIWidgets.Slider, "Glow in the text color: 0 is non-emissive paint; 1 restores the original glow.", "0 1 0.01", category: "Surface Text")]
	protected float m_fEmissionStrength;

	[Attribute("0", UIWidgets.Slider, "Projected Paint only: shine where headlights and other lights reflect off the paint, from matte at 0 to mirror smooth at 1.", "0 1 0.01", category: "Surface Text")]
	protected float m_fGloss;

	[Attribute("0", UIWidgets.Slider, "Uneven paint coverage inside the letters. Zero restores clean lettering.", "0 1 0.01", category: "Surface Text")]
	protected float m_fPaintGrain;

	[Attribute("0", UIWidgets.Slider, "Speckled feathering around each letter. High detail keeps the spray fine on large lettering. Zero disables overspray.", "0 1 0.01", category: "Surface Text")]
	protected float m_fOverspray;

	[Attribute("2", UIWidgets.EditBox, "Surface width in metres. Text fits within this area without stretching.", "0.01 1000", category: "Surface Text")]
	protected float m_fWidth;

	[Attribute("0.5", UIWidgets.EditBox, "Surface height in metres. Use the entity transform to rotate and scale the whole label.", "0.01 1000", category: "Surface Text")]
	protected float m_fHeight;

	[Attribute("0", UIWidgets.CheckBox, "Repeat each line's characters across Width at the size Height sets, ending at the last whole character that fits. Runs a pattern such as a checker strip to any length.", category: "Surface Text")]
	protected bool m_bRepeat;

	// Shared materials read these per label.
	vector m_vColor;
	vector m_vEmissive;
	float m_fOpacity;
	float m_fFillOpacity;
	float m_fOversprayOpacity;

	protected ref Resource m_Mesh;
	protected ref map<string, ref Material> m_ProjectionMaterials = new map<string, ref Material>();
	protected ref array<ref ST_SurfaceTextReceiver> m_NewReceivers = {};
	protected ref map<IEntity, ref ST_SurfaceTextReceiver> m_Receivers = new map<IEntity, ref ST_SurfaceTextReceiver>();
	protected int m_iSprayDecals;
	protected string m_sTextOverride;
	protected static const float CELL = 128;
	protected static const float ATLAS_BASELINE = 100;

	override void OnPostInit(IEntity owner)
	{
		if (System.IsConsoleApp()) return;
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode())
		{
			// Wait for receivers and parent transforms; temporary editor clones need no paint.
			m_bPreviewDirty = true;
			return;
		}
#endif
		GetGame().GetCallqueue().CallLater(Build, 100, false);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(Build);
		Clear(owner);
	}

	string GetText()
	{
		return m_sText;
	}

	//! Paints text in place of the authored Text; an empty string restores Text.
	void SetTextOverride(string text)
	{
		if (text == m_sTextOverride || System.IsConsoleApp())
			return;
		m_sTextOverride = text;
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode())
		{
			if (GetOwner().GetFlags() & EntityFlags.VISIBLE) Build();
			else m_bPreviewDirty = true;
			return;
		}
#endif
		ScriptCallQueue queue = GetGame().GetCallqueue();
		queue.Remove(Build);
		queue.CallLater(Build, 100, false);
	}

	protected void Clear(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(UpdatePaint);
		foreach (ST_SurfaceTextReceiver receiver : m_Receivers)
			receiver.Clear(owner.GetWorld());
		m_Receivers.Clear();
		m_iSprayDecals = 0;
		m_ProjectionMaterials.Clear();
		m_NewReceivers.Clear();
		if (m_Mesh && owner && !owner.IsDeleted()) owner.SetObject(null, "");
		m_Mesh = null;
	}

	protected string Describe()
	{
		string text = m_sText;
		if (!m_sTextOverride.IsEmpty()) text = m_sTextOverride;
		int end;
		while (end < text.Length() && end < 24) ST_SurfaceFont.ReadCodepoint(text, end);
		if (end < text.Length()) text = text.Substring(0, end) + "...";
		text.Replace("\n", " ");
		return string.Format("label \"%1\" at %2", text, GetOwner().GetOrigin());
	}

	protected void Build()
	{
		Clear(GetOwner());
		UpdatePaint(true);
	}

	protected void UpdatePaint(bool initial)
	{
		IEntity terrain;
		if (m_iSurfaceMode == 1)
		{
			if (m_fWidth <= 0 || m_fHeight <= 0 || m_fProjectionDepth <= 0) return;
			IEntity owner = GetOwner();
			if (m_bParentMeshOnly)
			{
				IEntity parent = owner.GetParent();
				while (parent && (!parent.GetVObject() || !parent.GetVObject().ToMeshObject()))
					parent = parent.GetParent();
				if (!parent) return;
				AddReceiver(parent);
			}
			else
				terrain = CollectReceivers(owner, initial);
			if (!initial && m_NewReceivers.IsEmpty()) return;
		}
		Paint(initial, terrain);
		m_NewReceivers.Clear();
	}

	protected IEntity CollectReceivers(IEntity owner, bool initial)
	{
		vector transform[4];
		owner.GetWorldTransform(transform);
		vector half = Vector(m_fWidth, m_fHeight, m_fProjectionDepth) * 0.5;
		World world = owner.GetWorld();
		for (int i = m_Receivers.Count() - 1; i >= 0; i--)
		{
			ST_SurfaceTextReceiver old = m_Receivers.GetElement(i);
			if (old.m_Entity && old.m_Object == old.m_Entity.GetVObject()) continue;
			m_iSprayDecals -= old.m_SprayCount;
			old.Clear(world);
			m_Receivers.RemoveElement(i);
		}
		// QueryEntitiesByOBB misses receivers placed at a scale other than 1, so query the label box's world AABB.
		vector extent;
		for (int worldAxis = 0; worldAxis < 3; worldAxis++)
			for (int labelAxis = 0; labelAxis < 3; labelAxis++)
				extent[worldAxis] = extent[worldAxis] + Math.AbsFloat(transform[labelAxis][worldAxis]) * half[labelAxis];
		world.QueryEntitiesByAABB(transform[3] - extent, transform[3] + extent, CollectNewReceiver);
		// Some collision meshes are available to traces only.
		TraceOBB trace = new TraceOBB();
		trace.Start = transform[3];
		trace.Flags = TraceFlags.ENTS;
		trace.Exclude = owner;
		for (int axis = 0; axis < 3; axis++)
		{
			trace.Mat[axis] = transform[axis].Normalized();
			half[axis] = half[axis] * transform[axis].Length();
		}
		trace.Mins = -half;
		trace.Maxs = half;
		world.TracePosition(trace, CollectTracedReceiver);
		if (!initial || Vehicle.Cast(owner.GetRootParent()) || ChimeraCharacter.Cast(owner.GetRootParent())) return null;
		trace.Flags = TraceFlags.WORLD;
		world.TracePosition(trace, null);
		if (trace.TraceEnt && !m_Receivers.Contains(trace.TraceEnt)) AddReceiver(trace.TraceEnt);
		return trace.TraceEnt;
	}

	protected bool CollectTracedReceiver(IEntity receiver, vector start, vector direction)
	{
		CollectNewReceiver(receiver);
		return false; // Continue the overlap query through every receiver.
	}

	protected bool CollectNewReceiver(IEntity receiver)
	{
		ST_SurfaceTextReceiver known = m_Receivers.Get(receiver);
		if (known)
		{
			if (known.m_Decals.IsEmpty() && known.UpdateBounds(GetOwner()))
				m_NewReceivers.Insert(known);
			return true;
		}
		if (!receiver.GetVObject() || receiver.FindComponent(ST_SurfaceTextComponent))
			return true;
		if (!receiver.GetVObject().ToMeshObject()) return true;
		IEntity labelRoot = GetOwner().GetRootParent();
		IEntity receiverRoot = receiver.GetRootParent();
		// Paint authored on a moving character or vehicle belongs to that assembly.
		if (labelRoot != receiverRoot && (Vehicle.Cast(labelRoot) || ChimeraCharacter.Cast(labelRoot)
			|| Vehicle.Cast(receiverRoot) || ChimeraCharacter.Cast(receiverRoot)))
			return true;
		AddReceiver(receiver);
		return true;
	}

	protected void AddReceiver(IEntity entity)
	{
		ST_SurfaceTextReceiver receiver = new ST_SurfaceTextReceiver();
		receiver.m_Entity = entity;
		receiver.m_Object = entity.GetVObject();
		receiver.UpdateBounds(GetOwner());
		m_Receivers.Insert(entity, receiver);
		m_NewReceivers.Insert(receiver);
	}

	protected void Paint(bool initial, IEntity terrain)
	{
		IEntity owner = GetOwner();
		string text = m_sText;
		if (!m_sTextOverride.IsEmpty()) text = m_sTextOverride;
		if (text.IsEmpty() || m_fWidth <= 0 || m_fHeight <= 0) return;
		ST_SurfaceFont font = ST_SurfaceFont.Get();
		if (!font) return;
		Color color = m_Color;
		if (!m_sHexColor.IsEmpty() && !ParseHex(m_sHexColor, color))
		{
			Print(string.Format("ST_SurfaceText: invalid Hex Color on %1; use #RRGGBB or #RRGGBBAA. Using the color picker.", Describe()), LogLevel.WARNING);
			color = m_Color;
		}
		m_vColor = Vector(color.R(), color.G(), color.B());
		m_vEmissive = m_vColor * Math.Clamp(m_fEmissionStrength, 0, 1);
		m_fOpacity = color.A();

		text.Replace("\\n", "\n");
		if (m_bRepeat) text = RepeatText(text, font);
		array<vector> glyphs = {};
		array<int> lineWidths = {};
		int column, row, longest, offset;
		while (offset < text.Length())
		{
			int codepoint = ST_SurfaceFont.ReadCodepoint(text, offset);
			if (codepoint == 13) continue;
			if (codepoint == 10)
			{
				lineWidths.Insert(column);
				row++;
				column = 0;
				continue;
			}
			if (codepoint == 9) column += 4;
			else
			{
				if (codepoint != 32)
				{
					if (glyphs.Count() == ST_SurfaceTextMeshBuffers.MAX_GLYPHS)
					{
						Print(string.Format("ST_SurfaceText: %1 exceeds %2 visible characters.", Describe(), ST_SurfaceTextMeshBuffers.MAX_GLYPHS), LogLevel.ERROR);
						return;
					}
					glyphs.Insert(Vector(column, row, font.Glyph(codepoint)));
				}
				column++;
			}
			longest = Math.Max(longest, column);
		}
		lineWidths.Insert(column);
		if (glyphs.IsEmpty()) return;
		float width = longest * font.m_fAdvance;
		float height = (row + 1) * font.m_fLineHeight;
		float scale = Math.Min(m_fWidth / width, m_fHeight / height);
		int count = glyphs.Count();
		float grain = Math.Clamp(m_fPaintGrain, 0, 1);
		float overspray = Math.Clamp(m_fOverspray, 0, 1);
		array<ref ST_SurfaceTextMeshBuffers> spray;
		vector worldTransform[4];
		owner.GetWorldTransform(worldTransform);
		if (m_iDetail == 1 && overspray > 0 && scale * 70 * worldTransform[1].Length() >= 0.3)
		{
			ST_SurfaceSpray builder = new ST_SurfaceSpray();
			float sprayDepth;
			if (m_iSurfaceMode == 1) sprayDepth = m_fProjectionDepth;
			spray = builder.Build(owner, font, glyphs, lineWidths, height, scale, sprayDepth);
		}
		array<ref ST_SurfaceTextMeshBuffers> batches = {};
		batches.Resize((font.m_aHighCodepoints.Count() + 31) / 32 + 1);
		for (int i = 0; i < count; i++)
		{
			vector glyph = glyphs[i];
			int page = font.Page(glyph[2], m_iDetail == 1);
			ST_SurfaceTextMeshBuffers buffers = batches[page];
			if (!buffers)
			{
				buffers = new ST_SurfaceTextMeshBuffers();
				buffers.m_Page = page;
				if (page > 0) buffers.m_Columns = 8;
				batches[page] = buffers;
			}
			int slot = buffers.m_Count++;
			float lineWidth = lineWidths[(int)glyph[1]] * font.m_fAdvance;
			float left = (glyph[0] * font.m_fAdvance - (CELL - font.m_fAdvance) * 0.5 - lineWidth * 0.5) * scale;
			float top = (height * 0.5 - glyph[1] * font.m_fLineHeight + ATLAS_BASELINE - font.m_fAscent) * scale;
			float right = left + CELL * scale;
			float bottom = top - CELL * scale;
			int v = slot * 4;
			buffers.m_Vertices[v] = Vector(left, bottom, 0);
			buffers.m_Vertices[v + 1] = Vector(right, bottom, 0);
			buffers.m_Vertices[v + 2] = Vector(right, top, 0);
			buffers.m_Vertices[v + 3] = Vector(left, top, 0);
			int index = glyph[2];
			int variant = ((int)glyph[0] + (int)glyph[1] * 7 + index * 11) & 3;
			if (page > 0) index = font.HighGlyph(index, variant);
			else if (grain > 0 || overspray > 0) index = font.SprayGlyph(index, variant);
			float columns = buffers.m_Columns;
			float u0 = Math.Mod(index, columns) / columns;
			float v0 = Math.Floor(index / columns) / columns;
			float u1 = u0 + 1 / columns;
			float v1 = v0 + 1 / columns;
			int t = slot * 8;
			buffers.m_UV[t] = u0; buffers.m_UV[t + 1] = v1;
			buffers.m_UV[t + 2] = u1; buffers.m_UV[t + 3] = v1;
			buffers.m_UV[t + 4] = u1; buffers.m_UV[t + 5] = v0;
			buffers.m_UV[t + 6] = u0; buffers.m_UV[t + 7] = v0;
			int j = slot * 6;
			buffers.m_Indices[j] = v; buffers.m_Indices[j + 1] = v + 1; buffers.m_Indices[j + 2] = v + 2;
			buffers.m_Indices[j + 3] = v; buffers.m_Indices[j + 4] = v + 2; buffers.m_Indices[j + 5] = v + 3;
		}
		ResourceName material = "{1B1F7C932C614C4F}Materials/ST_SurfaceText.emat";
		if (grain > 0) material = "{1EA2E96B4DB34DF0}Materials/ST_SurfaceText_Grain.emat";
		array<string> materials = {material};
		array<float> opacities = {m_fOpacity};
		m_fFillOpacity = m_fOpacity * (1 - grain);
		m_fOversprayOpacity = m_fOpacity * overspray;
		if (m_iSurfaceMode == 1 && spray)
		{
			int previousSpray = m_iSprayDecals;
			foreach (ST_SurfaceTextMeshBuffers projectedSpray : spray)
			{
				if (CreateMaterials(owner, projectedSpray.m_Materials, {m_fOversprayOpacity}, projectedSpray) && BuildProjection(owner, projectedSpray, terrain)) continue;
				foreach (ST_SurfaceTextReceiver receiver : m_NewReceivers)
					receiver.Clear(owner.GetWorld());
				m_iSprayDecals = previousSpray;
				spray = null;
				break;
			}
		}
		if (grain > 0 && grain < 1)
		{
			materials.Insert("{B16DD5BFC3814676}Materials/ST_SurfaceText_Fill.emat");
			opacities.Insert(m_fFillOpacity);
		}
		if (overspray > 0)
		{
			materials.Insert("{74690E408D244ACA}Materials/ST_SurfaceText_Overspray.emat");
			opacities.Insert(m_fOversprayOpacity);
		}
		foreach (ST_SurfaceTextMeshBuffers batch : batches)
		{
			if (!batch) continue;
			array<string> pageMaterials = materials;
			if (batch.m_Page > 0)
			{
				int highPage = batch.m_Page - 1;
				pageMaterials = {};
				if (grain > 0) pageMaterials.Insert(font.HighMaterial(highPage, 1));
				else pageMaterials.Insert(font.HighMaterial(highPage, 0));
				if (grain > 0 && grain < 1) pageMaterials.Insert(font.HighMaterial(highPage, 2));
				if (overspray > 0 && !spray) pageMaterials.Insert(font.HighMaterial(highPage, 3));
			}
			if (m_iSurfaceMode == 0) batch.m_Materials = pageMaterials;
			else if (!CreateMaterials(owner, pageMaterials, opacities, batch))
			{
				if (initial) Clear(owner);
				Print(string.Format("ST_SurfaceText: cannot load the paint materials for %1.", Describe()), LogLevel.ERROR);
				return;
			}
			if (m_iSurfaceMode == 1) BuildProjection(owner, batch, terrain);
		}
		if (m_iSurfaceMode == 0)
		{
			if (spray)
				foreach (ST_SurfaceTextMeshBuffers sprayBatch : spray) batches.Insert(sprayBatch);
			m_Mesh = BuildMesh(owner, batches);
		}
		else if (initial && !m_bParentMeshOnly && !SCR_Global.IsEditMode(owner))
			GetGame().GetCallqueue().CallLater(UpdatePaint, 1000, true, false);
	}

	protected string RepeatText(string text, ST_SurfaceFont font)
	{
		text.Replace("\r", "");
		array<string> lines = {};
		text.Split("\n", lines, false);
		// The margin keeps a Width that is an exact multiple from losing its last character to rounding.
		int columns = Math.Max(1, Math.Floor(m_fWidth * lines.Count() * font.m_fLineHeight / (m_fHeight * font.m_fAdvance) + 0.001));
		// Stop one past the cap: Build reports any label over it.
		int visible;
		foreach (int row, string line : lines)
		{
			array<string> characters = {};
			int offset = 0;
			while (offset < line.Length())
			{
				int start = offset;
				ST_SurfaceFont.ReadCodepoint(line, offset);
				characters.Insert(line.Substring(start, offset - start));
			}
			string repeated = "";
			for (int column = 0; column < columns && !characters.IsEmpty() && visible <= ST_SurfaceTextMeshBuffers.MAX_GLYPHS; column++)
			{
				string character = characters[column % characters.Count()];
				if (character != " " && character != "\t") visible++;
				repeated += character;
			}
			lines[row] = repeated;
		}
		return SCR_StringHelper.Join("\n", lines);
	}

	protected bool CreateMaterials(IEntity owner, array<string> materials, array<float> opacities, ST_SurfaceTextMeshBuffers buffers)
	{
		array<string> projectedNames = {};
		for (int pass = 0; pass < materials.Count(); pass++)
		{
			string name = string.Format("ST_Paint_%1_%2_%3", owner.GetID(), buffers.m_Page, pass);
			projectedNames.Insert(name);
			if (m_ProjectionMaterials.Contains(name)) continue;
			Resource sourceResource = Resource.Load(materials[pass]);
			if (!sourceResource || !sourceResource.IsValid()) return false;
			BaseContainer source = sourceResource.GetResource().ToBaseContainer();
			ResourceName texture;
			source.Get("OpacityMap", texture);
			map<string, string> params = new map<string, string>();
			params.Insert("OpacityMap", texture);
			params.Insert("BlendMode", "AlphaBlend");
			params.Insert("Cull", "none");
			params.Insert("ZBias", "2");
			params.Insert("Sort", "decal");
			params.Insert("SortBias", pass.ToString());
			array<string> properties = {"AlphaTest", "RoughnessScale", "EmissiveLV", "EmissiveAbsoluteLV"};
			foreach (string property : properties)
			{
				float value;
				source.Get(property, value);
				params.Insert(property, value.ToString());
			}
			if (m_fGloss > 0)
			{
				float roughness;
				source.Get("RoughnessScale", roughness);
				params.Set("RoughnessScale", (roughness * (1 - Math.Clamp(m_fGloss, 0, 1))).ToString());
				// The paint replaces the surface's own roughness under it.
				params.Insert("GBufferRoughness", "1");
			}
			Material projected = Material.Create(name, "MatPBRDecal", params);
			if (!projected) return false;
			// AtlasLayout stores the number of columns minus one; the editor's list stops at 8x8.
			projected.SetParam("AtlasLayout", buffers.m_Columns - 1);
			projected.SetParam("Color", m_vColor);
			projected.SetParam("Emissive", m_vEmissive);
			projected.SetParam("AlphaMul", opacities[pass]);
			m_ProjectionMaterials.Set(name, projected);
		}
		buffers.m_Materials = projectedNames;
		return true;
	}

	protected bool BuildProjection(IEntity owner, ST_SurfaceTextMeshBuffers buffers, IEntity terrain)
	{
		vector transform[4];
		owner.GetWorldTransform(transform);
		vector direction = transform[2].Normalized();
		// The engine turns a decal's angle from world up across the projection, or from the projection crossed with
		// world X when the projection's |Y| is at least its |X|.
		vector zero = vector.Up - direction * direction[1];
		if (Math.AbsFloat(direction[0]) <= Math.AbsFloat(direction[1]))
			zero = Vector(0, direction[2], -direction[1]);
		float angle = -Math.Atan2(vector.Dot(transform[0].Normalized(), zero), vector.Dot(transform[1].Normalized(), zero));
		float depth = m_fProjectionDepth * transform[2].Length();
		float size = (buffers.m_Vertices[1][0] - buffers.m_Vertices[0][0]) * transform[0].Length();
		World world = owner.GetWorld();
		vector halfDepth = Vector(0, 0, m_fProjectionDepth * 0.5);
		for (int glyph = 0; glyph < buffers.m_Count; glyph++)
		{
			vector bottomLeft = buffers.m_Vertices[glyph * 4];
			vector topRight = buffers.m_Vertices[glyph * 4 + 2];
			vector origin = ((bottomLeft + topRight) * 0.5).Multiply4(transform) - direction * depth * 0.5;
			float stretch = 1;
			if (buffers.m_SurfaceSpray)
			{
				vector a = buffers.m_Vertices[glyph * 4];
				vector b = buffers.m_Vertices[glyph * 4 + 1];
				vector c = buffers.m_Vertices[glyph * 4 + 2];
				vector d = buffers.m_Vertices[glyph * 4 + 3];
				vector localAlong = (c + d - a - b) * 0.5;
				vector along = localAlong.Multiply3(transform);
				vector across = Vector(-localAlong[1], localAlong[0], 0).Multiply3(transform).Normalized();
				size = 0.02;
				stretch = along.Length() / size;
				angle = -Math.Atan2(vector.Dot(along.Normalized(), zero), vector.Dot(across, zero));
				origin = ((a + b + c + d) * 0.25).Multiply4(transform) - direction * depth * 0.5;
				for (int axis = 0; axis < 3; axis++)
				{
					bottomLeft[axis] = Math.Min(Math.Min(a[axis], b[axis]), Math.Min(c[axis], d[axis]));
					topRight[axis] = Math.Max(Math.Max(a[axis], b[axis]), Math.Max(c[axis], d[axis]));
				}
			}
			int columns = buffers.m_Columns;
			int atlasIndex = Math.Round(buffers.m_UV[glyph * 8] * columns) + Math.Round(buffers.m_UV[glyph * 8 + 7] * columns) * columns;
			if (buffers.m_SurfaceSpray) atlasIndex = 0;
			foreach (ST_SurfaceTextReceiver receiver : m_NewReceivers)
			{
				if (receiver.m_Entity != terrain && !Math3D.IntersectionBoxBox(receiver.m_Min, receiver.m_Max, bottomLeft - halfDepth, topRight + halfDepth)) continue;
				foreach (string projectedMaterial : buffers.m_Materials)
				{
					if (buffers.m_SurfaceSpray && m_iSprayDecals == 1024) return false;
					Decal decal = world.CreateDecal(receiver.m_Entity, origin, direction, 0, depth, angle, size, stretch, projectedMaterial, 0, 0xFFFFFFFF, atlasIndex);
					if (!decal) continue;
					receiver.m_Decals.Insert(decal);
					if (buffers.m_SurfaceSpray)
					{
						m_iSprayDecals++;
						receiver.m_SprayCount++;
					}
				}
			}
		}
		return true;
	}

	protected Resource BuildMesh(IEntity entity, array<ref ST_SurfaceTextMeshBuffers> batches)
	{
		// Workbench's child-mesh inspector cannot inspect generated paint-layer entities.
		// Three paint passes for eight atlas pages, plus four surface-spray batches.
		int vertexCounts[28];
		int indexCounts[28];
		string materialNames[28];
		int submesh;
		foreach (ST_SurfaceTextMeshBuffers batch : batches)
		{
			if (!batch) continue;
			foreach (string material : batch.m_Materials)
			{
				vertexCounts[submesh] = batch.m_Count * 4;
				indexCounts[submesh] = batch.m_Count * 6;
				materialNames[submesh++] = material;
			}
		}
		Resource resource = MeshObject.Create(submesh, vertexCounts, indexCounts, materialNames, MeshObjectFlags.UPDATE_BOUNDBOX | MeshObjectFlags.DUMMY_TANGENTS);
		if (!resource || !resource.IsValid()) return null;
		MeshObject mesh = resource.GetResource().ToMeshObject();
		submesh = 0;
		foreach (ST_SurfaceTextMeshBuffers buffers : batches)
		{
			if (!buffers) continue;
			for (int pass = 0; pass < buffers.m_Materials.Count(); pass++)
			{
				if (!buffers.m_SurfaceSpray)
					for (int vertex = 0; vertex < buffers.m_Count * 4; vertex++)
						buffers.m_Vertices[vertex][2] = -0.0001 * pass;
				mesh.UpdateVerts(submesh, buffers.m_Vertices, buffers.m_UV);
				mesh.UpdateIndices(submesh++, buffers.m_Indices);
			}
		}
		entity.SetObject(mesh, "");
		entity.SetVComponentFlags(VCFlags.DYNAMICBBOX | VCFlags.NOFILTER);
		entity.SetFlags(EntityFlags.VISIBLE | EntityFlags.UPDATE_LINK);
		entity.Update();
		return resource;
	}

	protected bool ParseHex(string hex, out Color color)
	{
		hex.TrimInPlace();
		hex.ToLower();
		if (hex.StartsWith("#"))
			hex = hex.Substring(1, hex.Length() - 1);
		if (hex.Length() != 6 && hex.Length() != 8)
			return false;
		int rgb;
		int alpha = 255;
		for (int i = 0; i < hex.Length(); i++)
		{
			int digit = "0123456789abcdef".IndexOf(hex.Substring(i, 1));
			if (digit < 0)
				return false;
			if (i < 6)
				rgb = (rgb << 4) | digit;
			else if (i == 6)
				alpha = digit;
			else
				alpha = (alpha << 4) | digit;
		}
		color = Color.FromIntSRGB((alpha << 24) | rgb);
		return true;
	}

#ifdef WORKBENCH
	protected bool m_bPreviewDirty;
	protected vector m_PreviewTransform[4];

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	override bool _WB_OnKeyChanged(IEntity owner, BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		m_bPreviewDirty = true;
		return false;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode()) return;
		if (!(owner.GetFlags() & EntityFlags.VISIBLE))
		{
			if (m_Mesh || !m_ProjectionMaterials.IsEmpty()) Clear(owner);
			m_bPreviewDirty = true;
			return;
		}
		if (m_iSurfaceMode == 1 || (m_iDetail == 1 && m_fOverspray > 0))
		{
			vector transform[4];
			owner.GetWorldTransform(transform);
			for (int axis = 0; axis < 4; axis++)
				if (transform[axis] != m_PreviewTransform[axis]) m_bPreviewDirty = true;
			if (m_bPreviewDirty) Math3D.MatrixCopy(transform, m_PreviewTransform);
		}
		if (!m_bPreviewDirty) return;
		m_bPreviewDirty = false;
		BaseContainer source = GetComponentSource(owner);
		if (source)
		{
			source.Get("m_iSurfaceMode", m_iSurfaceMode);
			source.Get("m_fProjectionDepth", m_fProjectionDepth);
			source.Get("m_bParentMeshOnly", m_bParentMeshOnly);
			source.Get("m_iDetail", m_iDetail);
			source.Get("m_sText", m_sText);
			source.Get("m_Color", m_Color);
			source.Get("m_sHexColor", m_sHexColor);
			source.Get("m_fEmissionStrength", m_fEmissionStrength);
			source.Get("m_fGloss", m_fGloss);
			source.Get("m_fPaintGrain", m_fPaintGrain);
			source.Get("m_fOverspray", m_fOverspray);
			source.Get("m_fWidth", m_fWidth);
			source.Get("m_fHeight", m_fHeight);
			source.Get("m_bRepeat", m_bRepeat);
		}
		Build();
	}
#endif
}
