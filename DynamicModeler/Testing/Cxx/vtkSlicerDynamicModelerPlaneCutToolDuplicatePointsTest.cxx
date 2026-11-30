#include "vtkMRMLDynamicModelerNode.h"
#include "vtkSlicerDynamicModelerPlaneCutTool.h"

// MRML includes
#include <vtkMRMLMarkupsPlaneNode.h>
#include <vtkMRMLModelNode.h>
#include <vtkMRMLScene.h>

// VTK includes
#include <vtkCellArray.h>
#include <vtkCleanPolyData.h>
#include <vtkFeatureEdges.h>
#include <vtkIdList.h>
#include <vtkLinearExtrusionFilter.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataNormals.h>
#include <vtkSmartPointer.h>
#include <vtkTriangleFilter.h>

// STD includes
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

// Capped plane cut of a closed surface that has duplicated, coincident points.
//
// Such surfaces are closed geometrically, but the faces on the two sides of a seam do not share points.
// They are common: vtkPolyDataNormals duplicates the points at sharp edges, and the OBJ reader duplicates
// the points where the texture coordinates are discontinuous (e.g. the output of the FastQuadric method
// of the Decimation module). The cut contour is split into open pieces where it crosses a seam,
// and where the cut is not convex the pieces could not be joined: the capped outputs had holes.

namespace
{
constexpr double VOLUME_TOLERANCE = 1e-3;

//----------------------------------------------------------------------------
// Prism with a C-shaped (non-convex) cross-section of area 700, from z = 0 to z = 40,
// whose points are duplicated at the sharp edges.
vtkSmartPointer<vtkPolyData> CreatePrismWithSplitEdges()
{
  const double crossSectionPoints[8][2] =
    { { 0.0, 0.0 }, { 30.0, 0.0 }, { 30.0, 10.0 }, { 10.0, 10.0 }, { 10.0, 20.0 }, { 30.0, 20.0 }, { 30.0, 30.0 }, { 0.0, 30.0 } };
  vtkNew<vtkPoints> points;
  vtkNew<vtkCellArray> polygons;
  polygons->InsertNextCell(8);
  for (const double* crossSectionPoint : crossSectionPoints)
    {
    polygons->InsertCellPoint(points->InsertNextPoint(crossSectionPoint[0], crossSectionPoint[1], 0.0));
    }
  vtkNew<vtkPolyData> crossSection;
  crossSection->SetPoints(points);
  crossSection->SetPolys(polygons);

  vtkNew<vtkLinearExtrusionFilter> extrusionFilter;
  extrusionFilter->SetInputData(crossSection);
  extrusionFilter->SetExtrusionTypeToVectorExtrusion();
  extrusionFilter->SetVector(0.0, 0.0, 40.0);
  extrusionFilter->CappingOn();

  vtkNew<vtkTriangleFilter> triangleFilter;
  triangleFilter->SetInputConnection(extrusionFilter->GetOutputPort());

  // Merge the points of the extrusion, so that the points are only duplicated by the normals filter.
  vtkNew<vtkCleanPolyData> cleanFilter;
  cleanFilter->SetInputConnection(triangleFilter->GetOutputPort());

  vtkNew<vtkPolyDataNormals> normalsFilter;
  normalsFilter->SetInputConnection(cleanFilter->GetOutputPort());
  normalsFilter->SplittingOn();
  normalsFilter->SetFeatureAngle(30.0);
  normalsFilter->ConsistencyOn();
  normalsFilter->AutoOrientNormalsOn();
  normalsFilter->Update();

  vtkSmartPointer<vtkPolyData> prism = vtkSmartPointer<vtkPolyData>::New();
  prism->DeepCopy(normalsFilter->GetOutput());
  return prism;
}

//----------------------------------------------------------------------------
vtkSmartPointer<vtkPolyData> MergeCoincidentPoints(vtkPolyData* polyData)
{
  vtkNew<vtkCleanPolyData> cleanFilter;
  cleanFilter->SetInputData(polyData);
  cleanFilter->PointMergingOn();
  cleanFilter->ToleranceIsAbsoluteOn();
  cleanFilter->SetAbsoluteTolerance(0.0);
  cleanFilter->Update();
  vtkSmartPointer<vtkPolyData> mergedPolyData = vtkSmartPointer<vtkPolyData>::New();
  mergedPolyData->ShallowCopy(cleanFilter->GetOutput());
  return mergedPolyData;
}

//----------------------------------------------------------------------------
vtkIdType GetNumberOfOpenEdges(vtkPolyData* polyData)
{
  vtkNew<vtkFeatureEdges> featureEdges;
  featureEdges->SetInputData(polyData);
  featureEdges->BoundaryEdgesOn();
  featureEdges->NonManifoldEdgesOn();
  featureEdges->FeatureEdgesOff();
  featureEdges->ManifoldEdgesOff();
  featureEdges->Update();
  return featureEdges->GetOutput()->GetNumberOfCells();
}

//----------------------------------------------------------------------------
// Signed volume enclosed by the polygons, which is positive if the polygons are oriented outwards.
double ComputeVolume(vtkPolyData* polyData)
{
  double volume = 0.0;
  vtkNew<vtkIdList> pointIds;
  vtkCellArray* polys = polyData->GetPolys();
  for (vtkIdType cellIndex = 0; cellIndex < polys->GetNumberOfCells(); ++cellIndex)
    {
    polys->GetCellAtId(cellIndex, pointIds);
    double point0[3] = { 0.0 };
    polyData->GetPoint(pointIds->GetId(0), point0);
    for (vtkIdType index = 1; index + 1 < pointIds->GetNumberOfIds(); ++index)
      {
      double point1[3] = { 0.0 };
      double point2[3] = { 0.0 };
      double cross[3] = { 0.0 };
      polyData->GetPoint(pointIds->GetId(index), point1);
      polyData->GetPoint(pointIds->GetId(index + 1), point2);
      vtkMath::Cross(point1, point2, cross);
      volume += vtkMath::Dot(point0, cross) / 6.0;
      }
    }
  return volume;
}

//----------------------------------------------------------------------------
bool CheckOutput(vtkPolyData* output, double expectedVolume, const std::string& description)
{
  if (!output || output->GetNumberOfPolys() == 0)
    {
    std::cerr << description << " is empty" << std::endl;
    return false;
    }
  // The output is checked without merging points: the caps have to be connected to the cut surface.
  bool success = true;
  vtkIdType numberOfOpenEdges = GetNumberOfOpenEdges(output);
  if (numberOfOpenEdges != 0)
    {
    std::cerr << description << " is not closed, it has " << numberOfOpenEdges
              << " boundary or non-manifold edges" << std::endl;
    success = false;
    }
  double volume = ComputeVolume(output);
  if (std::abs(volume - expectedVolume) > VOLUME_TOLERANCE)
    {
    std::cerr << description << " has a volume of " << volume << ", expected " << expectedVolume << std::endl;
    success = false;
    }
  return success;
}

//----------------------------------------------------------------------------
struct PlaneDefinition
{
  double Origin[3];
  double Normal[3];
};

//----------------------------------------------------------------------------
bool TestCappedCut(const std::string& description, const std::vector<PlaneDefinition>& planes, const char* operationType,
  double expectedPositiveVolume, double expectedNegativeVolume)
{
  vtkNew<vtkMRMLScene> scene;
  vtkNew<vtkMRMLModelNode> inputModelNode;
  scene->AddNode(inputModelNode);
  inputModelNode->SetAndObservePolyData(CreatePrismWithSplitEdges());
  vtkNew<vtkMRMLModelNode> outputPositiveModelNode;
  scene->AddNode(outputPositiveModelNode);
  vtkNew<vtkMRMLModelNode> outputNegativeModelNode;
  scene->AddNode(outputNegativeModelNode);

  vtkNew<vtkMRMLDynamicModelerNode> dynamicModelerNode;
  scene->AddNode(dynamicModelerNode);
  dynamicModelerNode->SetNodeReferenceID("PlaneCut.InputModel", inputModelNode->GetID());
  dynamicModelerNode->SetNodeReferenceID("PlaneCut.OutputPositiveModel", outputPositiveModelNode->GetID());
  dynamicModelerNode->SetNodeReferenceID("PlaneCut.OutputNegativeModel", outputNegativeModelNode->GetID());
  dynamicModelerNode->SetAttribute("CapSurface", "1");
  dynamicModelerNode->SetAttribute("OperationType", operationType);
  for (const PlaneDefinition& plane : planes)
    {
    vtkNew<vtkMRMLMarkupsPlaneNode> planeNode;
    scene->AddNode(planeNode);
    planeNode->SetOrigin(plane.Origin);
    planeNode->SetNormal(plane.Normal);
    dynamicModelerNode->AddNodeReferenceID("PlaneCut.InputPlane", planeNode->GetID());
    }

  vtkNew<vtkSlicerDynamicModelerPlaneCutTool> planeCutTool;
  if (!planeCutTool->RunInternal(dynamicModelerNode))
    {
    std::cerr << description << ": plane cut failed to run" << std::endl;
    return false;
    }

  bool positiveOutputIsCorrect = CheckOutput(outputPositiveModelNode->GetPolyData(), expectedPositiveVolume,
    description + ": positive output");
  bool negativeOutputIsCorrect = CheckOutput(outputNegativeModelNode->GetPolyData(), expectedNegativeVolume,
    description + ": negative output");
  return positiveOutputIsCorrect && negativeOutputIsCorrect;
}
}

//----------------------------------------------------------------------------
int vtkSlicerDynamicModelerPlaneCutToolDuplicatePointsTest(int, char*[])
{
  // Make sure that the input reproduces the problem: open at the split edges, closed once coincident points are merged.
  vtkSmartPointer<vtkPolyData> prism = CreatePrismWithSplitEdges();
  vtkSmartPointer<vtkPolyData> mergedPrism = MergeCoincidentPoints(prism);
  vtkIdType numberOfOpenEdges = GetNumberOfOpenEdges(prism);
  vtkIdType numberOfOpenEdgesAfterMerging = GetNumberOfOpenEdges(mergedPrism);
  if (numberOfOpenEdges == 0 || numberOfOpenEdgesAfterMerging != 0
    || std::abs(ComputeVolume(mergedPrism) - 28000.0) > VOLUME_TOLERANCE)
    {
    std::cerr << "Input prism is expected to be closed once its coincident points are merged: " << numberOfOpenEdges
              << " open edges, " << numberOfOpenEdgesAfterMerging << " after merging coincident points" << std::endl;
    return EXIT_FAILURE;
    }

  // Remove a slab between two tilted planes, as when a segment of a bone is resected.
  // The thickness of the slab is 10 + 0.2 * (y - 15), and the cross-section is symmetric about y = 15,
  // so the volume of the slab is 700 * 10.
  const std::vector<PlaneDefinition> slabPlanes =
    {
    { { 15.0, 15.0, 25.0 }, { 0.05, -0.1, 1.0 } },
    { { 15.0, 15.0, 15.0 }, { 0.05, 0.1, 1.0 } },
    };
  bool success = true;
  success &= TestCappedCut("Slab removed by difference", slabPlanes, "Difference", 28000.0 - 7000.0, 7000.0);
  // The thickness of this slab is 10 - 0.1 * (x - 15), and the integral of x - 15 over the cross-section is -1000,
  // so the volume of the slab is 7000 + 100.
  const std::vector<PlaneDefinition> intersectionPlanes =
    {
    { { 15.0, 15.0, 25.0 }, { 0.05, 0.1, 1.0 } },
    { { 15.0, 15.0, 15.0 }, { 0.05, -0.1, -1.0 } },
    };
  success &= TestCappedCut("Slab removed by intersection", intersectionPlanes, "Intersection", 28000.0 - 7100.0, 7100.0);
  return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
