#
# @(#)Makefile
#
# Modification History:
#

# Makefile for Linux platform

DIR = $(shell pwd)
UNAME = $(shell uname)

TMPDIR = $(DIR)/tmp

ifeq ($(UNAME), AIX)
  CC = xlc
  CCFLAG = -g -O3
else
  CC = gcc
#  CCFLAG = -Wall -g -O3 -flto -fwhole-program
  CCFLAG = -Wall -g
endif

#CCFLAG = -Wall -g -fopenmp
INCLUDEDIR = -I. -I../include -I../../RingBuf/include -I../../NuLib/include
LIBDIR = -L../lib -L../../RingBuf/bin/static -L../../NuLib/bin
LIBS = -lRBLog -lRingBuf -lNuUtil -lpthread -lrt #-ltcmalloc
COMPILE = $(CC) $(INCLUDEDIR) $(CCFLAG) $(LIBDIR)

TARGET = TestWriter TestLog
.PHONY: all clean init TestLog TestWriter

all: init $(TARGET)
	@echo "---- end of build ----"

init:
	@if [ ! -d $(TMPDIR) ]; \
	then \
		mkdir -p $(TMPDIR); \
	fi

TestWriter: TestWriter.c
	@echo "---- Compile $< ----"
	$(COMPILE) -o $(TMPDIR)/$@ $< $(LIBS)
	@echo .

TestLog: TestLog.c
	@echo "---- Compile $< ----"
	$(COMPILE) -o $(TMPDIR)/$@ $< $(LIBS)
	@echo .

%: %.c
	@echo "---- Compile $< ----"
	$(COMPILE) -o $(TMPDIR)/$@ $< $(LIBS)
	@echo .

#%.o: %.c
#	@echo "---- Compile $< ----"
#	$(COMPILE) -o $(TMPDIR)/$@ -c $<
#	@echo .

clean:
	@echo "---- clean all object file ----"
	cd $(TMPDIR); rm -f $(TARGET)

