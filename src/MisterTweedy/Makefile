# Project Name
TARGET = mister_tweedy

# Uncomment to use LGPL (like ReverbSc, etc.)
#USE_DAISYSP_LGPL=1

# Sources and Hothouse header files
CPP_SOURCES = mister_tweedy.cpp ../hothouse.cpp
C_INCLUDES = -I..

# make DIAG=1 prints CPU load and glitch counters over USB serial (see MODEL.md)
ifdef DIAG
C_DEFS += -DMISTER_TWEEDY_DIAG
endif

# Library Locations
LIBDAISY_DIR = ../../libDaisy
DAISYSP_DIR = ../../DaisySP

# Core location, and generic Makefile.
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile

# Global helpers
include ../Makefile
