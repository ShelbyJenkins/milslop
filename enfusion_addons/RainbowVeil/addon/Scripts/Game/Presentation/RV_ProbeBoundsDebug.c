// Persistent client-local wireframes owned by the validated probe generation.
// Shows runtime cave-probe box bounds.
class RV_ProbeBoundsDebug
{
	protected ref array<ref Shape> m_Shapes = {};

	void AddBox(vector centre, vector tangent, vector outward, vector size)
	{
		vector top[4];
		vector bottom[4];
		vector uprights[8];
		vector side = tangent * size[0] * 0.5;
		vector depth = outward * size[2] * 0.5;
		top[0] = centre - side - depth;
		top[1] = centre + side - depth;
		top[2] = centre + side + depth;
		top[3] = centre - side + depth;
		for (int i = 0; i < 4; i++)
		{
			vector corner = top[i];
			corner[1] = centre[1] - size[1] * 0.5;
			bottom[i] = corner;
			uprights[i * 2] = corner;
			corner[1] = centre[1] + size[1] * 0.5;
			top[i] = corner;
			uprights[i * 2 + 1] = corner;
		}
		ShapeFlags flags = ShapeFlags.NOZBUFFER | ShapeFlags.NOZWRITE;
		m_Shapes.Insert(Shape.CreateLinesLoop(0xFF44DDFF, flags, top, 4, 2));
		m_Shapes.Insert(Shape.CreateLinesLoop(0xFFEE66DD, flags, bottom, 4, 2));
		m_Shapes.Insert(Shape.CreateSeparateLines(0xFFFFDD44, flags, uprights, 8, 2));
	}
}
