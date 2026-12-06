.PHONY: image kernel check reproducibility
PROFILE ?= mirror-cma256
image:
	bash scripts/build-in-container.sh image --profile "$(PROFILE)"
kernel:
	bash scripts/build-in-container.sh kernel --profile "$(PROFILE)"
check:
	bash scripts/build-system.sh --mode checks
reproducibility:
	bash scripts/build-in-container.sh reproducibility --profile "$(PROFILE)"
