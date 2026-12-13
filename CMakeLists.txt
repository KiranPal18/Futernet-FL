build_lib(
  LIBNAME futurenet-fl
  SOURCE_FILES
    model/fl-workload-config.cc
    model/fl-participation-policy.cc
    model/fl-training-delay-model.cc
    model/fl-transfer-application.cc
    model/fl-client-application.cc
    model/fl-server-application.cc
    helper/fl-helper.cc
  HEADER_FILES
    model/fl-workload-config.h
    model/fl-participation-policy.h
    model/fl-training-delay-model.h
    model/fl-round-metrics.h
    model/fl-transfer-application.h
    model/fl-client-application.h
    model/fl-server-application.h
    helper/fl-helper.h
  LIBRARIES_TO_LINK ${libcore} ${libnetwork} ${libinternet}
  TEST_SOURCES test/fl-test-suite.cc
)
