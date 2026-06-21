#---------------------------------------------------------------------------------
# CLEAR VARIABLES
#---------------------------------------------------------------------------------
.SUFFIXES:

#---------------------------------------------------------------------------------
# TARGET CONFIGURATION
#---------------------------------------------------------------------------------
TARGET      :=  usbredir-tester
BUILD       :=  build
SOURCE      :=  src
DATA        :=  data
INCLUDES    :=  include

#---------------------------------------------------------------------------------
# COMPILER CONFIGURATION (devkitPro / devkitA64)
#---------------------------------------------------------------------------------
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

include $(DEVKITPRO)/libnx/switch_rules

CC      := aarch64-none-elf-gcc
CXX     := aarch64-none-elf-g++
OBJCOPY := aarch64-none-elf-objcopy
AS      := aarch64-none-elf-as
LD      := aarch64-none-elf-g++

#---------------------------------------------------------------------------------
# COMPILER AND LINKER FLAGS
#---------------------------------------------------------------------------------
ARCH    :=  -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE

CFLAGS  :=  -g -Wall -O3 -ffunction-sections \
            $(ARCH) \
            -D__SWITCH__

CXXFLAGS:=  $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++20

ASFLAGS :=  -g $(ARCH)

LDFLAGS =   -specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBS    :=  -lnx

#---------------------------------------------------------------------------------
# INCLUDES & SOURCES
#---------------------------------------------------------------------------------
INCLUDE :=  -I$(INCLUDES) -I$(DEVKITPRO)/libnx/include -I$(SOURCE)
LIBDIRS :=  -L$(DEVKITPRO)/libnx/lib

# Find all source files recursively
SOURCES :=  $(shell find $(SOURCE) -name '*.cpp' -o -name '*.c')
OFILES  :=  $(patsubst $(SOURCE)/%,$(BUILD)/%.o,$(SOURCES))

#---------------------------------------------------------------------------------
# RULES
#---------------------------------------------------------------------------------
.PHONY: all clean

all: $(TARGET).nro

$(TARGET).nro: $(TARGET).elf

$(TARGET).elf: $(OFILES)
	@mkdir -p $(dir $@)
	$(LD) $(LDFLAGS) $(LIBDIRS) $^ $(LIBS) -o $@

$(BUILD)/%.cpp.o: $(SOURCE)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c $< -o $@

$(BUILD)/%.c.o: $(SOURCE)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -c $< -o $@

clean:
	@rm -rf $(BUILD) $(TARGET).elf $(TARGET).nro *.map
	@echo "Cleaned build directory"
