[EntityEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Translucent ocean cross-section ruler. Move its horizontal center; zero follows mean sea level and its length follows ocean wind through successive crests and troughs.", dynamicBox: true)]
class NS_OceanHeightRulerEntityClass : GenericEntityClass {}

class NS_OceanHeightRulerEntity : GenericEntity
{
	[Attribute("1", UIWidgets.CheckBox, "Show the ruler in Edit mode and in game. Dedicated servers do not draw it.", category: "Ocean ruler")]
	protected bool m_bEnabled;
	[Attribute("100", UIWidgets.Slider, "Horizontal length in metres along ocean wind, crossing successive wave crests and troughs. The placed X/Z is its center; vertical zero follows mean sea level. Thickness is 0.5 m and height is -50 to +50 m.", "10 1000 1", category: "Ocean ruler")]
	protected float m_fLength;
	[Attribute("0.25", UIWidgets.Slider, "Opacity of the spectrum so the water remains visible through it.", "0.05 0.8 0.05", category: "Ocean ruler")]
	protected float m_fOpacity;

	protected ref array<ref Shape> m_Shapes = {};
	protected ref array<ref DebugTextWorldSpace> m_Labels = {};
	protected ref array<vector> m_LabelOffsets = {};
	protected float m_BuiltLength, m_BuiltOpacity, m_LastAngle;
	protected vector m_LastCenter;
	protected int m_LastUpdate;

	void NS_OceanHeightRulerEntity(IEntitySource src, IEntity parent)
	{
		if (!System.IsConsoleApp())
		{
			SetEventMask(EntityEvent.FRAME);
			SetFlags(EntityFlags.ACTIVE);
		}
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		UpdateRuler();
	}

	protected bool ReadWindAngle(out float degrees)
	{
		ResourceName simulation, surface;
		BaseWorld world = GetWorld();
		NS_OceanMaterialBinding.GetWorldSource(world,simulation,surface);
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode())
		{
			WorldEditorAPI api = _WB_GetEditorAPI();
			for (int i = 0; api && i < api.GetEditorEntityCount(); i++)
			{
				IEntitySource source = api.GetEditorEntity(i);
				if (GenericWorldEntity.Cast(api.SourceToEntity(source)))
				{
					source.Get("OceanSimulation",simulation);
					break;
				}
			}
		}
#endif
		if (NS_OceanMaterialBinding.GetWindAngle(world,simulation,degrees)) return true;
		if (simulation.IsEmpty()) return false;
		Resource resource = Resource.Load(simulation);
		if (!resource || !resource.IsValid()) return false;
		BaseContainer data = resource.GetResource().ToBaseContainer();
		return data && data.Get("OceanWindAngle",degrees);
	}

	protected void UpdateRuler()
	{
		if (System.GetTickCount(m_LastUpdate) < 100) return;
		m_LastUpdate = System.GetTickCount();
		BaseWorld world = GetWorld();
		float angle;
		if (!m_bEnabled || System.IsConsoleApp() || !world || !world.IsOcean()
			|| !ReadWindAngle(angle) || !NS_WaveHudStatistics.Finite(angle))
		{
			ClearRuler();
			return;
		}
		float length = Math.Clamp(m_fLength,10,1000);
		float opacity = Math.Clamp(m_fOpacity,0.05,0.8);
		bool rebuild = m_Shapes.IsEmpty() || length != m_BuiltLength || opacity != m_BuiltOpacity;
		if (rebuild) BuildRuler(length,opacity);
		vector center = GetOrigin();
		center[1] = world.GetOceanBaseHeight();
		angle = NS_SeaStateValues.WrapDegrees(angle);
		if (!rebuild && center == m_LastCenter && angle == m_LastAngle) return;
		m_LastCenter = center;
		m_LastAngle = angle;
		float radians = angle * Math.DEG2RAD;
		vector transform[4];
		// Native ocean angles use +X at zero. Slice along propagation across wave crests.
		transform[0] = Vector(Math.Cos(radians),0,Math.Sin(radians));
		transform[1] = vector.Up;
		transform[2] = Vector(-Math.Sin(radians),0,Math.Cos(radians));
		transform[3] = center;
		foreach (Shape shape : m_Shapes) shape.SetMatrix(transform);
		vector textTransform[4];
		Math3D.MatrixCopy(transform,textTransform);
		foreach (int index, DebugTextWorldSpace label : m_Labels)
		{
			textTransform[3] = m_LabelOffsets[index].Multiply4(transform);
			label.SetTransform(textTransform);
		}
	}

	protected int Spectrum(float height, float opacity)
	{
		// Red, yellow, green, cyan, blue, magenta; mirror around zero without wrapping.
		float phase = Math.AbsFloat(height)*0.1;
		float red = Math.Clamp(Math.AbsFloat(phase-3)-1,0,1);
		float green = Math.Clamp(2-Math.AbsFloat(phase-2),0,1);
		float blue = Math.Clamp(2-Math.AbsFloat(phase-4),0,1);
		return ARGBF(opacity,red,green,blue);
	}

	protected void AddLines(array<vector> points, int color, float thickness)
	{
		vector vertices[512];
		for (int offset = 0; offset < points.Count(); offset += 512)
		{
			int count = Math.Min(512,points.Count()-offset);
			for (int i = 0; i < count; i++) vertices[i] = points[offset+i];
			m_Shapes.Insert(Shape.CreateSeparateLines(color,ShapeFlags.VISIBLE | ShapeFlags.NOZWRITE,vertices,count,thickness));
		}
	}

	protected void BuildRuler(float length, float opacity)
	{
		ClearRuler();
		m_BuiltLength = length;
		m_BuiltOpacity = opacity;
		float half = length*0.5;
		ShapeFlags fill = ShapeFlags.VISIBLE | ShapeFlags.TRANSP | ShapeFlags.NOZWRITE | ShapeFlags.NOOUTLINE;
		// Only exterior faces: horizontal faces between bands produce visible stripes.
		for (int band = -100; band < 100; band++)
		{
			float bottom = band*0.5;
			float top = bottom+0.5;
			vector a = Vector(-half,bottom,-0.25), b = Vector(half,bottom,-0.25);
			vector c = Vector(half,top,-0.25), d = Vector(-half,top,-0.25);
			vector e = Vector(-half,bottom,0.25), f = Vector(half,bottom,0.25);
			vector g = Vector(half,top,0.25), h = Vector(-half,top,0.25);
			vector vertices[] = {a,d,b, b,d,c, e,f,h, f,g,h, a,e,d, e,h,d, b,c,f, f,c,g};
			m_Shapes.Insert(Shape.CreateTris(Spectrum(bottom+0.25,opacity),fill,vertices,8));
		}
		vector caps[] = {
			Vector(-half,50,-0.25), Vector(-half,50,0.25), Vector(half,50,-0.25),
			Vector(half,50,-0.25), Vector(-half,50,0.25), Vector(half,50,0.25),
			Vector(-half,-50,-0.25), Vector(half,-50,-0.25), Vector(-half,-50,0.25),
			Vector(half,-50,-0.25), Vector(half,-50,0.25), Vector(-half,-50,0.25)
		};
		m_Shapes.Insert(Shape.CreateTris(Spectrum(50,opacity),fill,caps,4));
		array<vector> minor = {}, five = {}, ten = {}, spines = {}, zero = {};
		// Include both ends and the center, with additional scales no more than 50 m apart.
		int intervals = Math.Max(2,2*Math.Ceil(length/100));
		float spacing = length/intervals;
		vector textTransform[4];
		Math3D.MatrixIdentity4(textTransform);
		for (int column = 0; column <= intervals; column++)
		{
			float x = -half+column*spacing;
			for (int side = -1; side <= 1; side += 2)
			{
				float z = side*0.26;
				spines.Insert(Vector(x,-50,z)); spines.Insert(Vector(x,50,z));
				for (int height = -50; height <= 50; height++)
				{
					array<vector> marks = minor;
					float width = 1;
					if (height%5 == 0) { marks = five; width = 2.5; }
					if (height%10 == 0) { marks = ten; width = 4; }
					width = Math.Min(width,spacing*0.4);
					float left = x-width*0.5;
					if (column == 0) left = x;
					else if (column == intervals) left = x-width;
					marks.Insert(Vector(left,height,z)); marks.Insert(Vector(left+width,height,z));
				}
			}
			for (int mark = -50; mark <= 50; mark += 10)
			{
				string text = mark.ToString() + " m";
				if (mark > 0) text = "+" + text;
				m_LabelOffsets.Insert(Vector(x,mark+0.7,0));
				m_Labels.Insert(DebugTextWorldSpace.CreateInWorld(GetWorld(),text,DebugTextFlags.CENTER | DebugTextFlags.FACE_CAMERA,textTransform,1,Color.WHITE,0x99000000));
			}
		}
		zero.Insert(Vector(-half,0,-0.27)); zero.Insert(Vector(half,0,-0.27));
		zero.Insert(Vector(-half,0,0.27)); zero.Insert(Vector(half,0,0.27));
		AddLines(spines,0xFFB0B0B0,1);
		AddLines(minor,Color.WHITE,1);
		AddLines(five,Color.WHITE,2);
		AddLines(ten,Color.WHITE,3);
		AddLines(zero,Color.RED,3);
	}

	protected void ClearRuler()
	{
		m_Shapes.Clear();
		m_Labels.Clear();
		m_LabelOffsets.Clear();
	}

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource source;
		if (api) source = api.EntityToSource(this);
		if (!source || api.IsGameMode() || !api.IsEntityLayerVisible(source.GetSubScene(),source.GetLayerID()))
		{
			ClearRuler();
			return;
		}
		UpdateRuler();
	}

	override void _WB_GetBoundBox(inout vector min, inout vector max, IEntitySource src)
	{
		float radius = Math.Clamp(m_fLength,10,1000)*0.5+5;
		float zero = GetWorld().GetOceanBaseHeight()-GetOrigin()[1];
		min = Vector(-radius,zero-51,-radius);
		max = Vector(radius,zero+52,radius);
	}

	override void _WB_OnDelete(IEntitySource src) { ClearRuler(); }
#endif

	void ~NS_OceanHeightRulerEntity() { ClearRuler(); }
}
