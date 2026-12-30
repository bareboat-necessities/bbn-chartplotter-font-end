# Depot 20f4706 finishes a press at 500 ms even if no widget accepts the hold.
# Keep an uncancelled press eligible for dragging when there is no hold owner.
# Remove this patch once the pinned Depot supports dragging after a hold.
# Compile a private copy so FETCHCONTENT_SOURCE_DIR_UWD stays untouched.
function(helm_enable_hold_drag)
    set(source "${uwd_SOURCE_DIR}/src/ui/ui.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" original)
    string(SHA256 digest "${original}")
    if(NOT digest STREQUAL "1ddd9231a91c9ad46ce06076a81de67093e0b1fd47defcd610ea13c0ab4f1545")
        message(STATUS "Using a different Depot ui.cpp, skipping the hold and drag patch")
        return()
    endif()
    string(REPLACE
        "if (phase_ == Phase::pressed && distance(position, finger->start) >= drag_threshold)"
        "const bool unclaimed = phase_ == Phase::finished && pressing_ && !holder_;
  if ((phase_ == Phase::pressed || unclaimed) && distance(position, finger->start) >= drag_threshold)"
        patched "${original}")
    set(copy "${CMAKE_CURRENT_BINARY_DIR}/uwd-hold-drag.cpp")
    file(CONFIGURE OUTPUT "${copy}" CONTENT "${patched}" @ONLY)
    get_target_property(sources uwd_core SOURCES)
    list(REMOVE_ITEM sources src/ui/ui.cpp)
    set_property(TARGET uwd_core PROPERTY SOURCES "${sources};${copy}")
endfunction()

helm_enable_hold_drag()
