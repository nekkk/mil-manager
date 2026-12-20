#pragma once

#include <string>

#include <borealis.hpp>

#include "mil/models.hpp"

namespace hub {

class PillButton;

class DetailsActivity : public brls::Activity {
public:
    explicit DetailsActivity(std::string entryId);
    ~DetailsActivity() override;
    brls::View* createContentView() override;

private:
    void refreshAction();
    const mil::CheatBuildRecord* suggestedCheatBuild() const;
    const mil::CatalogVariant* suggestedVariant() const;
    void addPackageVariants(brls::Box* container, const mil::CatalogEntry& entry);
    void addCheatBuilds(brls::Box* container, const mil::CatalogEntry& entry);
    void addSaveVariants(brls::Box* container, const mil::CatalogEntry& entry);

    std::string entryId_;
    std::size_t listener_ = 0;
    PillButton* actionButton_ = nullptr;
    brls::Label* statusLabel_ = nullptr;
    brls::Box* progressFill_ = nullptr;
    brls::Box* progressTrack_ = nullptr;
};

}  // namespace hub
