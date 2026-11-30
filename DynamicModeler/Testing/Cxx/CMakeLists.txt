set(KIT qSlicer${MODULE_NAME}Module)

#-----------------------------------------------------------------------------
set(KIT_TEST_SRCS
  vtkSlicerDynamicModelerPlaneCutToolDuplicatePointsTest.cxx
  vtkSlicerDynamicModelerPlaneCutToolRegressionTest.cxx
  vtkSlicerDynamicModelerPlaneCutToolTest.cxx
  )

#-----------------------------------------------------------------------------
slicerMacroConfigureModuleCxxTestDriver(
  NAME ${KIT}
  SOURCES ${KIT_TEST_SRCS}
  WITH_VTK_DEBUG_LEAKS_CHECK
  WITH_VTK_ERROR_OUTPUT_CHECK
  )

#-----------------------------------------------------------------------------
simple_test(vtkSlicerDynamicModelerPlaneCutToolTest)
simple_test(vtkSlicerDynamicModelerPlaneCutToolDuplicatePointsTest)
simple_test(vtkSlicerDynamicModelerPlaneCutToolRegressionTest)
