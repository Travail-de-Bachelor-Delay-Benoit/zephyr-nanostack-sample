# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(nanostack_wisun_sample)

target_sources(app PRIVATE src/main.c)
target_sources_ifdef(CONFIG_APP_WISUN_ROLE_BORDER_ROUTER app PRIVATE src/border_router.c)
target_sources_ifdef(CONFIG_APP_WISUN_ROLE_NODE app PRIVATE src/node.c)

target_link_libraries(app PRIVATE zephyr_library_nanostack)
