//! A fixed probe records passing waves; intermediate ripples remain inside a
//! mean-level upcrossing cycle. No adjustable prominence filter changes the count.
class NS_WaveHudSeries
{
 ref array<float> m_Heights = {};
}

class NS_WaveHudReading
{
 float m_Height = -1;
 float m_Span, m_CheckError, m_ResolutionError, m_MaxGap;
 float m_MeanCrest, m_MeanTrough, m_MeanHeight, m_Period, m_Hm0;
 int m_Waves;
 bool m_Stable;
}

class NS_WaveHudCycleTotals
{
 float m_Crests, m_Troughs, m_Periods;
}

class NS_WaveHudWavelengthSample
{
 float m_Time, m_Total;
 int m_Count;
}

//! One reading of a probe record that must not change until Finish. Each Step adds one
//! probe, so a caller can spread the pass over frames.
class NS_WaveHudMeasurement
{
 protected ref array<float> m_Times;
 protected ref array<ref NS_WaveHudSeries> m_Probes;
 protected int m_First, m_Middle, m_Count, m_Probe;
 protected ref NS_WaveHudReading m_Result = new NS_WaveHudReading();
 protected ref array<float> m_All = {}, m_Early = {}, m_Late = {}, m_Coarse = {}, m_Downward = {};
 protected ref array<ref NS_WaveHudSeries> m_Groups = {};
 protected ref NS_WaveHudCycleTotals m_Totals = new NS_WaveHudCycleTotals();
 protected float m_Variance;
 protected ref FileHandle m_Log;

 void NS_WaveHudMeasurement(array<float> times, array<ref NS_WaveHudSeries> probes, int first, string diagnosticPath)
 {
  m_Times = times;
  m_Probes = probes;
  m_First = first;
  m_Count = times.Count();
  m_Result.m_Span = m_Times[m_Count-1]-m_Times[first];
  m_Middle = first;
  for (int t = first+1; t < m_Count; t++)
  {
   m_Result.m_MaxGap = Math.Max(m_Result.m_MaxGap,m_Times[t]-m_Times[t-1]);
   if (m_Times[t] <= m_Times[first]+m_Result.m_Span*0.5) m_Middle = t;
  }
  for (int g = 0; g < 4; g++) m_Groups.Insert(new NS_WaveHudSeries());
  if (diagnosticPath == "") return;
  m_Log = FileIO.OpenFile(diagnosticPath + "/waves.csv",FileMode.WRITE);
  if (m_Log) m_Log.WriteLine("probe,start_s,end_s,mean_m,crest_at_s,crest_m,trough_at_s,trough_m,height_m");
 }
 void ~NS_WaveHudMeasurement()
 {
  if (m_Log) m_Log.Close();
 }
 bool IsFinished() { return m_Probe >= NS_WaveHudStatistics.PROBES; }
 //! Samples each pass of one Step reads.
 int ProbeSamples() { return m_Count-m_First; }
 void Step()
 {
  int p = m_Probe;
  m_Probe++;
  array<float> measured = {};
  Waves(p,m_First,m_Count-1,1,1,measured,m_Log,m_Totals);
  array<float> elevations = m_Probes[p].m_Heights;
  float meanIntegral = 0;
  for (int a = m_First+1; a < m_Count; a++)
   meanIntegral += (elevations[a-1]+elevations[a])*0.5*(m_Times[a]-m_Times[a-1]);
  float mean = meanIntegral/m_Result.m_Span;
  for (int b = m_First+1; b < m_Count; b++)
  {
   float left = elevations[b-1]-mean, right = elevations[b]-mean;
   m_Variance += (left*left+left*right+right*right)/3*(m_Times[b]-m_Times[b-1]);
  }
  m_All.InsertAll(measured);
  // Interleaved grids span the entire patch, rather than neighbouring points
  // being treated as independent evidence for an optimistic confidence bound.
  int row = p/8;
  int group = (p%2)+2*(row%2);
  m_Groups[group].m_Heights.InsertAll(measured);
  Waves(p,m_First,m_Middle,1,1,m_Early);
  Waves(p,m_Middle,m_Count-1,1,1,m_Late);
  Waves(p,m_First,m_Count-1,2,1,m_Coarse);
  Waves(p,m_First,m_Count-1,1,-1,m_Downward);
 }
 NS_WaveHudReading Finish()
 {
  NS_WaveHudReading result = m_Result;
  result.m_Height = SignificantHeight(m_All);
  result.m_Waves = m_All.Count();
  result.m_Hm0 = 4*Math.Sqrt(Math.Max(0,m_Variance/(result.m_Span*NS_WaveHudStatistics.PROBES)));
  if (result.m_Waves > 0)
  {
   result.m_MeanCrest = m_Totals.m_Crests/result.m_Waves;
   result.m_MeanTrough = m_Totals.m_Troughs/result.m_Waves;
   result.m_MeanHeight = result.m_MeanCrest-result.m_MeanTrough;
   result.m_Period = m_Totals.m_Periods/result.m_Waves;
  }
  if (result.m_Height < 0) return result;
  result.m_CheckError = Math.Max(Difference(result.m_Height,SignificantHeight(m_Early)),Difference(result.m_Height,SignificantHeight(m_Late)));
  foreach (NS_WaveHudSeries groupSamples : m_Groups)
   result.m_CheckError = Math.Max(result.m_CheckError,Difference(result.m_Height,SignificantHeight(groupSamples.m_Heights)));
  result.m_CheckError = Math.Max(result.m_CheckError,Difference(result.m_Height,SignificantHeight(m_Downward)));
  result.m_ResolutionError = Difference(result.m_Height,SignificantHeight(m_Coarse));
  // These are observed consistency checks, not a statistical accuracy guarantee.
  result.m_Stable = result.m_Span >= 179.9 && result.m_Waves >= 100 && result.m_MaxGap <= 0.25 && result.m_CheckError <= 0.10 && result.m_ResolutionError <= 0.05;
  return result;
 }
 static float SignificantHeight(array<float> heights)
 {
  if (heights.Count() < 3) return -1;
  array<float> sorted = {};
  sorted.Copy(heights);
  sorted.Sort();
  // Fractional rank weighting avoids rounding jumps when the count changes.
  float remaining = sorted.Count()/3.0;
  float sum;
  for (int i = sorted.Count()-1; remaining > 0 && i >= 0; i--)
  {
   float weight = Math.Min(1, remaining);
   sum += sorted[i]*weight;
   remaining -= weight;
  }
  return sum/(sorted.Count()/3.0);
 }
 protected void Waves(int probeIndex, int first, int last, int stride, float sign, array<float> output, FileHandle log = null, NS_WaveHudCycleTotals totals = null)
 {
  if (last-first < 2*stride) return;
  array<float> heights = m_Probes[probeIndex].m_Heights;
  // Time-weighted mean removes a constant ocean offset without assuming an
  // exactly zero mean in a finite record. Actual frame times determine crossings.
  float integral;
  int end = first;
  for (int a = first+stride; a <= last; a += stride)
  {
   integral += (heights[a-stride]+heights[a])*0.5*(m_Times[a]-m_Times[a-stride]);
   end = a;
  }
  float mean = integral/(m_Times[end]-m_Times[first]);
  float start = -1, crest, trough, crestAt, troughAt;
  for (int b = first+stride; b <= end; b += stride)
  {
   float before = (heights[b-stride]-mean)*sign;
   float after = (heights[b]-mean)*sign;
   if (before <= 0 && after > 0)
   {
    float crossing = m_Times[b-stride]+(m_Times[b]-m_Times[b-stride])*(-before)/(after-before);
    if (start >= 0)
    {
     output.Insert(crest-trough);
     if (totals) { totals.m_Crests += crest; totals.m_Troughs += trough; totals.m_Periods += crossing-start; }
     if (log) log.WriteLine(string.Format("%1,%2,%3,%4,%5,%6,%7,%8,%9", probeIndex, start.ToString(-1,9), crossing.ToString(-1,9), mean.ToString(-1,9), crestAt.ToString(-1,9), crest.ToString(-1,9), troughAt.ToString(-1,9), trough.ToString(-1,9), (crest-trough).ToString(-1,9)));
    }
    start = crossing;
    crest = mean;
    trough = mean;
    crestAt = crossing;
    troughAt = crossing;
   }
   if (start < 0) continue;
   if (heights[b] > crest) { crest = heights[b]; crestAt = m_Times[b]; }
   if (heights[b] < trough) { trough = heights[b]; troughAt = m_Times[b]; }
  }
  // The two partial cycles at the record edges are never counted.
 }
 protected float Difference(float baseline, float other)
 {
  if (other < 0) return 1;
  return Math.AbsFloat(baseline-other)/Math.Max(baseline,0.000001);
 }
}

class NS_WaveHudStatistics
{
 static const int PROBES = 64;
 protected ref array<float> m_Times = {};
 protected ref array<ref NS_WaveHudSeries> m_Probes = {};
 protected ref array<ref NS_WaveHudWavelengthSample> m_Wavelengths = {};

 static bool Finite(float value)
 {
  return value == value && value > -1e10 && value < 1e10;
 }
 // Shared by the Play HUD and the editor calibrator.
 static bool SampleGrid(BaseWorld world, GenericWorldEntity ocean, vector origin, float span, array<float> elevations)
 {
  elevations.Clear();
  if (!world || !ocean || !world.IsOcean() || !Finite(span) || span <= 0) return false;
  float baseHeight = world.GetOceanBaseHeight();
  if (!Finite(baseHeight)) return false;
  for (int p = 0; p < PROBES; p++)
  {
   int row = p/8;
   int column = p%8;
   float x = origin[0]+(column+0.5)*span/8;
   float z = origin[2]+(row+0.5)*span/8;
   if (!Finite(x) || !Finite(z)) return false;
   float height = world.GetOceanHeight(x,z);
   if (!Finite(height)) return false;
   if (ocean.GetTerrain(x,z))
   {
    float bed = world.GetSurfaceY(x,z);
    if (!Finite(bed) || Math.Min(height,baseHeight)-bed < 0.2) return false;
   }
   elevations.Insert(height-baseHeight);
  }
  return true;
 }
 void Clear()
 {
  m_Times.Clear();
  m_Probes.Clear();
  ClearWavelength();
 }
 void ClearWavelength() { m_Wavelengths.Clear(); }

 void AddWavelength(float now, array<float> elevations, float spacing)
 {
  if (!elevations || elevations.Count() < 3 || spacing <= 0) return;
  int count = elevations.Count();
  float integral;
  for (int i = 1; i < count; i++) integral += (elevations[i-1]+elevations[i])*0.5;
  float mean = integral/(count-1);
  NS_WaveHudWavelengthSample sample = new NS_WaveHudWavelengthSample();
  sample.m_Time = now;
  float previous = -1;
  for (int j = 1; j < count; j++)
  {
   float before = elevations[j-1]-mean, after = elevations[j]-mean;
   if (before > 0 || after <= 0) continue;
   float crossing = (j-1-before/(after-before))*spacing;
   if (previous >= 0) { sample.m_Total += crossing-previous; sample.m_Count++; }
   previous = crossing;
  }
  m_Wavelengths.Insert(sample);
  while (!m_Wavelengths.IsEmpty() && m_Wavelengths[0].m_Time < now-300) m_Wavelengths.RemoveOrdered(0);
 }

 float Wavelength(float now, float seconds)
 {
  float total;
  int count;
  foreach (NS_WaveHudWavelengthSample sample : m_Wavelengths)
  {
   if (sample.m_Time < now-seconds) continue;
   total += sample.m_Total;
   count += sample.m_Count;
  }
  if (count == 0) return -1;
  return total/count;
 }
 bool AddSample(float now, array<float> heights)
 {
  if (!Finite(now) || !heights || heights.Count() != PROBES) return false;
  foreach (float height : heights) if (!Finite(height)) return false;
  int count = m_Times.Count();
  if (count > 0 && now <= m_Times[count-1]) return false;
  // Never bridge an interrupted capture with an invented passing wave.
  if (count > 0 && now-m_Times[count-1] > 0.5) Clear();
  if (m_Probes.IsEmpty())
  {
   for (int p = 0; p < PROBES; p++) m_Probes.Insert(new NS_WaveHudSeries());
  }
  m_Times.Insert(now);
  for (int q = 0; q < PROBES; q++) m_Probes[q].m_Heights.Insert(heights[q]);
  while (m_Times.Count() > 1 && m_Times[1] <= now-300)
  {
   m_Times.RemoveOrdered(0);
   foreach (NS_WaveHudSeries probe : m_Probes) probe.m_Heights.RemoveOrdered(0);
  }
  return true;
 }
 //! A copy that later samples leave unchanged, so a measurement of it can span frames.
 NS_WaveHudStatistics Freeze()
 {
  NS_WaveHudStatistics frozen = new NS_WaveHudStatistics();
  frozen.m_Times.Copy(m_Times);
  foreach (NS_WaveHudSeries probe : m_Probes)
  {
   NS_WaveHudSeries series = new NS_WaveHudSeries();
   series.m_Heights.Copy(probe.m_Heights);
   frozen.m_Probes.Insert(series);
  }
  return frozen;
 }
 //! Null without a current record; otherwise Step until IsFinished, then Finish.
 NS_WaveHudMeasurement BeginMeasure(float now, string diagnosticPath = "", float seconds = 300)
 {
  int count = m_Times.Count();
  if (count < 3 || now < m_Times[count-1] || now-m_Times[count-1] > 0.5) return null;
  int first;
  while (seconds < 300 && first < count-3 && m_Times[first] < m_Times[count-1]-seconds) first++;
  return new NS_WaveHudMeasurement(m_Times,m_Probes,first,diagnosticPath);
 }
 NS_WaveHudReading Measure(float now, string diagnosticPath = "", float seconds = 300)
 {
  NS_WaveHudMeasurement measurement = BeginMeasure(now,diagnosticPath,seconds);
  if (!measurement) return null;
  while (!measurement.IsFinished()) measurement.Step();
  return measurement.Finish();
 }
}
