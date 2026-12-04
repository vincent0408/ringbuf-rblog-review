#
# @(#)Makefile
#
# Modification History:
#

# Makefile for Linux platform

TARGET = RBLogWriter CalSize
SOURCE_WRITER = LogWriter_main.o
SOURCE_CALSZ = CalSizeLen_main.o

DIR = $(shell pwd)
UNAME = $(shell uname)

TMPDIR = $(DIR)/../tmp
BINDIR = ../bin
HEADERDIR = ../include

CC = gcc
CCFLAG = -Wall -g -std=c11 -O3 -finline-limit=3600 -fpic -ldl -D_GNU_SOURCE

INCLUDEDIR = -I. -I$(HEADERDIR) -I$(DIR)/../../NuLib/include/ -I$(DIR)/../../RingBuf/include/
LIBDIR = -L../lib -L../../RingBuf/bin/static -L../../NuLib/bin/PIC
LIBS = -lRBLog -lRingBuf -lNuUtil -lpthread -lm
COMPILE = $(CC) $(INCLUDEDIR) $(CCFLAG)

.PHONY: all clean

all: init $(addprefix $(TMPDIR)/, $(TARGET))
	@echo "---- end of build ----"

init:
	@if [ ! -d $(TMPDIR) ]; \
	then \
		mkdir -p $(TMPDIR); \
	fi
	@if [ ! -d $(BINDIR) ]; \
	then \
		mkdir -p  $(BINDIR); \
	fi

$(TMPDIR)/RBLogWriter: $(addprefix $(TMPDIR)/, $(SOURCE_WRITER))
	@echo "---- build execute $@ ----"
	cd $(TMPDIR) ; $(COMPILE) -o $(notdir $@ $^) $(LIBDIR) $(LIBS)
	@echo .

$(TMPDIR)/CalSize: $(addprefix $(TMPDIR)/, $(SOURCE_CALSZ))
	@echo "---- build execute $@ ----"
	cd $(TMPDIR) ; $(COMPILE) -o $(notdir $@ $^) $(LIBDIR) $(LIBS)
	@echo .

$(TMPDIR)/%.o: %.c
	@echo "---- Compile $< ----"
	$(COMPILE) -o $(TMPDIR)/$(notdir $@) -c $<
	@echo .

clean:
	@echo "---- clean all object file ----"
	cd $(TMPDIR) ; rm -f $(SOURCE_WRITER) $(SOURCE_CALSZ) $(TARGET)

install: all
	cd $(DIR)
	@echo "Install executables ... $(BINDIR)" ; \
	echo "Install executables ... $(TARGET)" ; \
	echo "cp $(addprefix $(TMPDIR)/, $(TARGET)) $(BINDIR)/"; \
	cp -p $(addprefix $(TMPDIR)/, $(TARGET)) $(BINDIR)/. ;

