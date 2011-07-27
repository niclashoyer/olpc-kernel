CP		= cp

OLPCBUILDBASE	= $(srctree)/olpc

HEAD            = $(shell git log -n1 --pretty=format:%h)

ifeq ($(BUILDNUMBER),)
BUILDNUMBER := 1
endif

ifeq ($(RPM),)
RPM := rpmbuild -v
endif

ifeq ($(strip $(EXTRAVERSION)),)
EXTRAVERSION_RPM = %{nil}
endif

# Directories

BUILDDIR	= /tmp/olpc-kernel/build
RPMSDIR		= $(OLPCBUILDBASE)/RPMS/
RPMSNOARCHDIR	= $(OLPCBUILDBASE)/RPMS/noarch
SRPMSDIR	= $(OLPCBUILDBASE)/SRPMS
SPECSDIR	= $(OLPCBUILDBASE)/SPECS
SOURCESDIR	= $(OLPCBUILDBASE)/SOURCES

SPECFILE_XO_1	 = $(SPECSDIR)/kernel-xo1.spec
SPECFILE_XO_1_5	 = $(SPECSDIR)/kernel-xo1.5.spec
SPECFILE_XO_1_75 = $(SPECSDIR)/kernel-xo1.75.spec

# Symlink
KERNELDIR	= linux-$(VERSION).$(PATCHLEVEL).$(SUBLEVEL)$(EXTRAVERSION)

# Kernel tarball for RPM
HEADTARBALL     = $(SOURCESDIR)/olpc-3.0-$(HEAD).tar.bz2
TARBALL		= $(SOURCESDIR)/olpc-3.0.tar.bz2

# Config file
CONFIG_SRC_XO_1	= arch/x86/configs/xo_1_defconfig
RPMCONFIGFILE_XO_1 = $(SOURCESDIR)/kernel-xo1-custom.config
CONFIG_SRC_XO_1_5 = arch/x86/configs/xo_1.5_defconfig
RPMCONFIGFILE_XO_1_5 = $(SOURCESDIR)/kernel-xo1.5-custom.config
CONFIG_SRC_XO_1_75 = arch/arm/configs/xo_175_defconfig
RPMCONFIGFILE_XO_1_75 = $(SOURCESDIR)/kernel-xo1.75-custom.config


# What to clean out
clean-dirs := $(BUILDDIR) $(RPMSDIR) $(SRPMSDIR)
CLEAN_FILES += $(RPMCONFIGFILE_XO_1) $(RPMCONFIGFILE_XO_1_5) $(RPMCONFIGFILE_XO_1_75) $(TARBALL) $(SOURCESDIR)/$(KERNELDIR)

#
# Update config files
#
$(RPMCONFIGFILE_XO_1) : $(CONFIG_SRC_XO_1)
	cp $(CONFIG_SRC_XO_1) $(RPMCONFIGFILE_XO_1)
$(RPMCONFIGFILE_XO_1_5) : $(CONFIG_SRC_XO_1_5)
	cp $(CONFIG_SRC_XO_1_5) $(RPMCONFIGFILE_XO_1_5)
$(RPMCONFIGFILE_XO_1_75) :  $(CONFIG_SRC_XO_1_75)
	cp $(CONFIG_SRC_XO_1_75) $(RPMCONFIGFILE_XO_1_75)
#
# Create a tarball out of the gittree
#
olpc-tarball $(TARBALL): $(HEADTARBALL)
	@echo "Linking tarball..."
	cd $(SOURCESDIR) && ln -sf olpc-3.0-$(HEAD).tar.bz2 olpc-3.0.tar.bz2

$(HEADTARBALL):
	@echo "Making tarball..."
	mkdir -p $(SOURCESDIR) && \
	(find $(SOURCESDIR) -type f -name 'olpc-3.0-*.tar.bz2' | grep -v $(HEAD) | xargs --no-run-if-empty rm ) && \
	git archive --format=tar --prefix=$(KERNELDIR)/  HEAD | bzip2  > $(HEADTARBALL)

#
# The XO Kernel RPM and its ingredients
#
xo_1-kernel-rpm: $(TARBALL) $(SPECFILE_XO_1) $(RPMCONFIGFILE_XO_1)
	mkdir -p $(BUILDDIR) $(RPMSNOARCHDIR) $(RPMSDIR) $(SRPMSDIR); \
	$(RPM) -ba $(SPECFILE_XO_1) \
	--target=i586 \
	--define "sublevel $(SUBLEVEL)" \
	--define "extraversion $(EXTRAVERSION_RPM)" \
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
	--define "extraversion $(EXTRAVERSION_RPM)" \
	--define "_builddir $(BUILDDIR)" \
	--define "_rpmdir $(RPMSDIR)" \
	--define "_sourcedir $(SOURCESDIR)" \
	--define "_specdir $(SPECSDIR)" \
	--define "_srcrpmdir $(SRPMSDIR)" \
	--define "head $(HEAD)" \
	--define "olpc $(BUILDNUMBER)" \
	--define "dist olpc"
#
# The XO 1.75 Kernel RPM and its ingredients
#
xo_1_75-kernel-rpm: $(TARBALL) $(SPECFILE_XO_1_75) $(RPMCONFIGFILE_XO_1_75)
	mkdir -p $(BUILDDIR) $(RPMSNOARCHDIR) $(RPMSDIR) $(SRPMSDIR); \
	$(RPM) -ba $(SPECFILE_XO_1_75) \
	--target=armv7l \
	--define "sublevel $(SUBLEVEL)" \
	--define "extraversion $(EXTRAVERSION_RPM)" \
	--define "_builddir $(BUILDDIR)" \
	--define "_rpmdir $(RPMSDIR)" \
	--define "_sourcedir $(SOURCESDIR)" \
	--define "_specdir $(SPECSDIR)" \
	--define "_srcrpmdir $(SRPMSDIR)" \
	--define "head $(HEAD)" \
	--define "olpc $(BUILDNUMBER)" \
	--define "dist olpc"

olpc-kernel-rpm: xo_1-kernel-rpm xo_1_5-kernel-rpm

