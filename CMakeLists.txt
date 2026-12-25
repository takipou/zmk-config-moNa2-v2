# moNa2 local module: scroll step clamp (roBa-like "max 1 notch per report")
if(CONFIG_ZMK_INPUT_PROCESSOR_SCROLL_CLAMP)
    target_sources(app PRIVATE src/input_processor_scroll_clamp.c)
endif()

# moNa2 local module: pointer acceleration (slow = fine, fast = far)
if(CONFIG_ZMK_INPUT_PROCESSOR_POINTER_ACCEL)
    target_sources(app PRIVATE src/input_processor_pointer_accel.c)
endif()
