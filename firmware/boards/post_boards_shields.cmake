# Runs after Zephyr (ZMK's fork) has resolved the board and shields, for every
# board root, including this module's.
#
# Later revisions of the remote (universal_remote_rev2, ...) share
# universal_remote.conf with rev 1. Zephyr only reads <shield>.conf, so add the
# shared file ahead of the revision's own .conf, which can then override it.

foreach(s ${SHIELD_AS_LIST})
  if(s MATCHES "^universal_remote_rev[0-9]+$" AND DEFINED SHIELD_DIR_${s})
    set(common_conf ${SHIELD_DIR_${s}}/universal_remote.conf)
    list(FIND shield_conf_files ${SHIELD_DIR_${s}}/${s}.conf own_conf_index)
    if(own_conf_index EQUAL -1)
      list(APPEND shield_conf_files ${common_conf})
    else()
      list(INSERT shield_conf_files ${own_conf_index} ${common_conf})
    endif()
  endif()
endforeach()
