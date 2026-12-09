[BaseContainerProps(configRoot: true)]
class ST_SurfaceFont
{
 [Attribute()] float m_fAdvance;
 [Attribute()] float m_fLineHeight;
 [Attribute()] float m_fAscent;
 [Attribute()] ref array<int> m_aCodepoints;
 [Attribute()] int m_iSprayVariantStart;
 [Attribute()] ref array<int> m_aSprayCodepoints;
 [Attribute()] ref array<int> m_aHighCodepoints;
 [Attribute()] ref array<string> m_aHighMaterialGUIDs;

 protected ref map<int, int> m_Glyphs = new map<int, int>();
 protected ref map<int, int> m_SprayGlyphs = new map<int, int>();
 protected ref map<int, int> m_HighGlyphs = new map<int, int>();
 protected static ref ST_SurfaceFont s_Font;

 static ST_SurfaceFont Get()
 {
  if (s_Font) return s_Font;
  Resource resource = Resource.Load("{429210B5691241AD}Assets/ST_Font.conf");
  if (!resource || !resource.IsValid()) return null;
  s_Font = ST_SurfaceFont.Cast(BaseContainerTools.CreateInstanceFromContainer(resource.GetResource().ToBaseContainer()));
  if (!s_Font) return null;
  foreach (int index, int codepoint : s_Font.m_aCodepoints)
   s_Font.m_Glyphs.Insert(codepoint, index);
  foreach (int index, int codepoint : s_Font.m_aSprayCodepoints)
   s_Font.m_SprayGlyphs.Insert(s_Font.Glyph(codepoint), index);
  foreach (int index, int codepoint : s_Font.m_aHighCodepoints)
   s_Font.m_HighGlyphs.Insert(s_Font.Glyph(codepoint), index);
  return s_Font;
 }

 int Page(int glyph, bool highDetail)
 {
  int index;
  if (highDetail && m_HighGlyphs.Find(glyph, index)) return index / 32 + 1;
  return 0;
 }

 int HighGlyph(int glyph, int variant)
 {
  int index;
  m_HighGlyphs.Find(glyph, index);
  return (index % 32) * 2 + (variant & 1);
 }

 string HighMaterial(int page, int pass)
 {
  // Assemble optional resources on demand so loading the font does not preload them.
  array<string> suffixes = {"", "_Grain", "_Fill", "_Overspray"};
  return string.Format("{%1}Materials/ST_SurfaceText_High_%2%3.emat", m_aHighMaterialGUIDs[page * 4 + pass], page, suffixes[pass]);
 }

 int SprayGlyph(int glyph, int variant)
 {
  int index;
  if (variant == 0 || !m_SprayGlyphs.Find(glyph, index)) return glyph;
  return m_iSprayVariantStart + (variant - 1) * m_aSprayCodepoints.Count() + index;
 }

 int Glyph(int codepoint)
 {
  int index;
  if (m_Glyphs.Find(codepoint, index)) return index;
  m_Glyphs.Find(63, index);
  return index;
 }

 static int ReadCodepoint(string text, inout int offset)
 {
  int codepoint = text.ToAscii(offset++) & 255;
  int remaining;
  if (codepoint >= 240) { codepoint &= 7; remaining = 3; }
  else if (codepoint >= 224) { codepoint &= 15; remaining = 2; }
  else if (codepoint >= 192) { codepoint &= 31; remaining = 1; }
  while (remaining-- > 0 && offset < text.Length())
   codepoint = (codepoint << 6) | (text.ToAscii(offset++) & 63);
  return codepoint;
 }
}
