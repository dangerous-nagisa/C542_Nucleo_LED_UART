# file-format: 1.0.0
if(CMAKE_BUILD_TYPE STREQUAL "debug_GCC_NUCLEO-C542RC")
  target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    main.c main.h
    generated/hal/mx_usart2.c generated/hal/mx_usart2.h)
endif()
