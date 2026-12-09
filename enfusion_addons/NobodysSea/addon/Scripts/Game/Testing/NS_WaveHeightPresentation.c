// Shared presentation for the Play HUD and the editor calibration display.
class NS_WaveHeightPresentation
{
 static string Height(NS_WaveHudReading reading)
 {
  if (!reading || reading.m_Height < 0) return "-- m";
  int decimals = 2;
  float scale = reading.m_Height;
  while (scale > 0 && scale < 0.1 && decimals < 6) { decimals++; scale *= 10; }
  return reading.m_Height.ToString(-1,decimals) + " m";
 }
 static string Status(NS_WaveHudReading reading)
 {
  if (!reading || reading.m_Height < 0) return "Waiting for complete waves";
  if (reading.m_Span < 179.9) return "Collecting: " + Math.Round(reading.m_Span).ToString() + " / 180 s";
  if (reading.m_Stable) return "Stable sample: " + Math.Round(reading.m_Span).ToString() + " s";
  return "Still variable - keep sampling";
 }
}
