CP		= cp

OLPCBUILDBASE	= $(srctree)/olpc

HEAD	= $(shell git status | grep --quiet modified || git status | grep --quiet Untracked; \
		if [ $$? -eq 0 ]; then echo `git log -n1 --pretty=format:%h`_DIRTY; \
		else git log -n1 --pretty=format:%h; fi)


ifeq ($(BUILDNUMBER),)
BUILDNUMBER := 1
endif

ifeq ($(RPM),)
RPM := rpmbuild
endif

# Directories

BUILDDIR	= /tmp/olpc-kernel/build
RPMSDIR		= $(OLPCBUILDBASE)/RPMS/
RPMSNOARCHDIR	= $(OLPCBUILDBASE)/RPMS/noarch
SRPMSDIR	= $(OLPCBUILDBASE)/SRPMS
SPECSDIR	= $(OLPCBUILDBASE)/SPECS
SOURCESDIR	= $(OLPCBUILDBASE)/SOURCES

SPECFILE_XO_1	= $(SPECSDIR)/kernel-xo1.spec
SPECFILE_XO_1_5	= $(SPECSDIR)/kernel-xo1.5.spec

# Symlink
KERNELDIR	= linux-$(VERSION).$(PATCHLEVEL).$(SUBLEVEL)$(EXTRAVERSION)

# Kernel tarball for RPM
TARBALL		= $(SOURCESDIR)/olpc-2.6.tar.bz2

# Config file
CONFIG_SRC_XO_1	= arch/x86/configs/xo_1_defconfig
RPMCONFIGFILE_XO_1 = $(SOURCESDIR)/kernel-xo1-custom.config
CONFIG_SRC_XO_1_5 = arch/x86/configs/xo_1.5_defconfig
RPMCONFIGFILE_XO_1_5 = $(SOURCESDIR)/kernel-xo1.5-custom.config

# What to clean out
clean-dirs := $(BUILDDIR) $(RPMSDIR) $(SRPMSDIR)
CLEAN_FILES += $(RPMCONFIGFILE_XO_1) $(RPMCONFIGFILE_XO_1_5) $(TARBALL) $(SOURCESDIR)/$(KERNELDIR)

#
# Update config files
#
$(RPMCONFIGFILE_XO_1) : $(CONFIG_SRC_XO_1)
	cp $(CONFIG_SRC_XO_1) $(RPMCONFIGFILE_XO_1)
$(RPMCONFIGFILE_XO_1_5) : $(CONFIG_SRC_XO_1_5)
	cp $(CONFIG_SRC_XO_1_5) $(RPMCONFIGFILE_XO_1_5)

#
# Create a tarball out of the gittree
#
olpc-tarball $(TARBALL):
	@echo "Making tarball..."
	mkdir -p $(SOURCESDIR) && \
	cd $(SOURCESDIR) && \
	rm -f $(KERNELDIR) && \
	ln -s $(srctree) $(KERNELDIR) && \
	tar -X $(OLPCBUILDBASE)/.tarignore -X $(srctree)/.gitignore \
		--exclude=$(KERNELDIR)/include/asm \
		--exclude=olpc/SOURCES/$(KERNELDIR) -hcjf $(TARBALL) $(KERNELDIR)/

#
# The XO Kernel RPM and its ingredients
#
xo_1-kernel-rpm: $(TARBALL) $(SPECFILE_XO_1) $(RPMCONFIGFILE_XO_1)
	mkdir -p $(BUILDDIR) $(RPMSNOARCHDIR) $(RPMSDIR) $(SRPMSDIR); \
	$(RPM) -ba $(SPECFILE_XO_1) \
	--target=i586 \
	--define "sublevel $(SUBLEVEL)" \
	--define "extraversion $(EXTRAVERSION)" \
	--define "_builddir $(BUILDDIR)" \
	--define "_rpmdir $(RPMSDIR)" \
	--define "_sourcedir $(SOURCESDIR)" \
	--define "_specdir $(SPECSDIR)" \
	--define "_srcrpmdir $(SRPMSDIR)" \
	--define "head $(HEAD)" \
	--define "olpc $(BUILDNUMBER)" \
	--define "dist olpc"

#
# The XO 1.5 Kernel RPM and its ingredients
#
xo_1_5-kernel-rpm: $(TARBALL) $(SPECFILE_XO_1_5) $(RPMCONFIGFILE_XO_1_5)
	mkdir -p $(BUILDDIR) $(RPMSNOARCHDIR) $(RPMSDIR) $(SRPMSDIR); \
	$(RPM) -ba $(SPECFILE_XO_1_5) \
	--target=i586 \
	--define "sublevel $(SUBLEVEL)" \
	--define "extraversion $(EXTRAVERSION)" \
	--define "_builddir $(BUILDDIR)" \
	--define "_rpmdir $(RPMSDIR)" \
	--define "_sourcedir $(SOURCESDIR)" \
	--define "_specdir $(SPECSDIR)" \
	--define "_srcrpmdir $(SRPMSDIR)" \
	--define "head $(HEAD)" \
	--define "olpc $(BUILDNUMBER)" \
	--define "dist olpc"

olpc-kernel-rpm: xo_1-kernel-rpm xo_1_5-kernel-rpm


