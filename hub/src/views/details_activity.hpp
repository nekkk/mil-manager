#pragma once

#include <string>

#include <borealis.hpp>

#include "mil/models.hpp"

namespace hub {

class DownloadStage;
class PillButton;
class SlantBox;
class ThemedLabel;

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
    ThemedLabel* statusLabel_ = nullptr;
    DownloadStage* stage_ = nullptr;  // lâmpada enchendo de luz, sobre a arte
    SlantBox* panel_ = nullptr;       // dados do pacote
};

}  // namespace hub
