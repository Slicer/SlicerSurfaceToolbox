"""
Test that Dynamic Modeler does not select an existing node as output when the selected output node is removed.

When the current node of a node selector is removed from the scene, the selector selects another node.
For an output selector, that node would be overwritten when the tool runs.
See https://github.com/Slicer/SlicerSurfaceToolbox/issues/90
"""

import qt
import slicer
import vtk


def addSphereModelNode(name):
  sphereSource = vtk.vtkSphereSource()
  sphereSource.SetThetaResolution(16)
  sphereSource.SetPhiResolution(16)
  sphereSource.Update()
  modelNode = slicer.mrmlScene.AddNewNodeByClass("vtkMRMLModelNode", name)
  modelNode.SetAndObservePolyData(sphereSource.GetOutput())
  modelNode.CreateDefaultDisplayNodes()
  return modelNode


def getNodeName(node):
  return node.GetName() if node else "None"


def getOutputNodeSelectorsByReferenceRole(moduleWidget):
  # Old selectors are only scheduled for deletion when the widgets are rebuilt
  qt.QCoreApplication.sendPostedEvents(None, qt.QEvent.DeferredDelete)
  outputNodesCollapsibleButton = slicer.util.findChild(moduleWidget, "OutputNodesCollapsibleButton")
  outputNodeSelectors = outputNodesCollapsibleButton.findChildren(slicer.qMRMLNodeComboBox)
  outputNodeSelectorsByReferenceRole = {
    outputNodeSelector.property("ReferenceRole"): outputNodeSelector for outputNodeSelector in outputNodeSelectors}
  if len(outputNodeSelectorsByReferenceRole) != len(outputNodeSelectors):
    raise Exception("Found more than one output node selector for the same reference role")
  return outputNodeSelectorsByReferenceRole


def checkOutputSelection(dynamicModelerNode, outputNodeSelector, expectedNode, description):
  referenceRole = outputNodeSelector.property("ReferenceRole")
  selectedNode = outputNodeSelector.currentNode()
  referencedNode = dynamicModelerNode.GetNodeReference(referenceRole)
  if selectedNode != expectedNode or referencedNode != expectedNode:
    raise Exception(f"{description}: {referenceRole} selector shows {getNodeName(selectedNode)}"
                    f" and the node references {getNodeName(referencedNode)}, expected {getNodeName(expectedNode)}")


slicer.mrmlScene.Clear(0)

inputModelNode = addSphereModelNode("Model_1")
otherModelNode = addSphereModelNode("Model_2")
otherModelNumberOfPoints = otherModelNode.GetPolyData().GetNumberOfPoints()
planeNode = slicer.mrmlScene.AddNewNodeByClass("vtkMRMLMarkupsPlaneNode", "Plane")
planeNode.SetCenter(0.0, 0.0, 0.0)
planeNode.SetNormal(1.0, 0.0, 0.0)

dynamicModelerNode = slicer.mrmlScene.AddNewNodeByClass("vtkMRMLDynamicModelerNode")
dynamicModelerNode.SetToolName("Plane cut")
dynamicModelerNode.SetNodeReferenceID("PlaneCut.InputModel", inputModelNode.GetID())
dynamicModelerNode.SetNodeReferenceID("PlaneCut.InputPlane", planeNode.GetID())

slicer.util.selectModule("DynamicModeler")
moduleWidget = slicer.modules.dynamicmodeler.widgetRepresentation()
slicer.util.findChild(moduleWidget, "SubjectHierarchyTreeView").setCurrentNode(dynamicModelerNode)
slicer.app.processEvents()
applyButton = slicer.util.findChild(moduleWidget, "ApplyButton")

outputNodeSelectors = getOutputNodeSelectorsByReferenceRole(moduleWidget)
if sorted(outputNodeSelectors.keys()) != ["PlaneCut.OutputNegativeModel", "PlaneCut.OutputPositiveModel"]:
  raise Exception(f"Unexpected output node selectors: {sorted(outputNodeSelectors.keys())}")
negativeModelSelector = outputNodeSelectors["PlaneCut.OutputNegativeModel"]
positiveModelSelector = outputNodeSelectors["PlaneCut.OutputPositiveModel"]

# Removing the selected output node must leave the output selector empty, also when other model nodes
# come after the removed node in the selector (the selector would select the next node) or before it
# (the selector would select the previous node).
negativeModelNode = slicer.mrmlScene.AddNewNodeByClass("vtkMRMLModelNode", "Negative")
nodeAfterNegativeModel = slicer.mrmlScene.AddNewNodeByClass("vtkMRMLModelNode", "Model_3")
negativeModelSelector.setCurrentNode(negativeModelNode)
positiveModelNode = slicer.mrmlScene.AddNewNodeByClass("vtkMRMLModelNode", "Positive")
positiveModelSelector.setCurrentNode(positiveModelNode)
checkOutputSelection(dynamicModelerNode, negativeModelSelector, negativeModelNode, "Negative output selected")
checkOutputSelection(dynamicModelerNode, positiveModelSelector, positiveModelNode, "Positive output selected")
if not applyButton.enabled:
  raise Exception("Apply button should be enabled when outputs are selected")

slicer.mrmlScene.RemoveNode(negativeModelNode)
slicer.app.processEvents()
checkOutputSelection(dynamicModelerNode, negativeModelSelector, None, "Negative output removed")
checkOutputSelection(dynamicModelerNode, positiveModelSelector, positiveModelNode, "Negative output removed")

slicer.mrmlScene.RemoveNode(positiveModelNode)
slicer.app.processEvents()
checkOutputSelection(dynamicModelerNode, negativeModelSelector, None, "Last output removed")
checkOutputSelection(dynamicModelerNode, positiveModelSelector, None, "Last output removed")
if applyButton.enabled:
  raise Exception("Apply button should be disabled when no output is selected")

# Removing a node that is not the selected output must keep the output selection
positiveModelNode = slicer.mrmlScene.AddNewNodeByClass("vtkMRMLModelNode", "Positive")
positiveModelSelector.setCurrentNode(positiveModelNode)
slicer.mrmlScene.RemoveNode(nodeAfterNegativeModel)
slicer.app.processEvents()
checkOutputSelection(dynamicModelerNode, positiveModelSelector, positiveModelNode, "Other model removed")

# Removing the output node with the "Delete current node" action of the selector
positiveModelSelector.removeCurrentNode()
slicer.app.processEvents()
checkOutputSelection(dynamicModelerNode, positiveModelSelector, None, "Output deleted from the selector")

# Removing the output node during batch processing
positiveModelNode = slicer.mrmlScene.AddNewNodeByClass("vtkMRMLModelNode", "Positive")
positiveModelSelector.setCurrentNode(positiveModelNode)
slicer.mrmlScene.StartState(slicer.vtkMRMLScene.BatchProcessState)
slicer.mrmlScene.RemoveNode(positiveModelNode)
slicer.mrmlScene.EndState(slicer.vtkMRMLScene.BatchProcessState)
slicer.app.processEvents()
# The module widget rebuilds the output node selectors when batch processing ends
positiveModelSelector = getOutputNodeSelectorsByReferenceRole(moduleWidget)["PlaneCut.OutputPositiveModel"]
checkOutputSelection(dynamicModelerNode, positiveModelSelector, None, "Output removed during batch processing")

# With continuous update, an output selected automatically would be overwritten immediately
positiveModelNode = slicer.mrmlScene.AddNewNodeByClass("vtkMRMLModelNode", "Positive")
positiveModelSelector.setCurrentNode(positiveModelNode)
dynamicModelerNode.SetContinuousUpdate(True)
slicer.app.processEvents()
if positiveModelNode.GetPolyData() is None or positiveModelNode.GetPolyData().GetNumberOfPoints() == 0:
  raise Exception("Continuous update did not run the plane cut tool")
slicer.mrmlScene.RemoveNode(positiveModelNode)
slicer.app.processEvents()
checkOutputSelection(dynamicModelerNode, positiveModelSelector, None, "Output removed with continuous update")
if otherModelNode.GetPolyData().GetNumberOfPoints() != otherModelNumberOfPoints:
  raise Exception(f"{otherModelNode.GetName()} was overwritten after the output node was removed")
dynamicModelerNode.SetContinuousUpdate(False)

print("DynamicModelerDeletedOutputSelectionTest passed")
