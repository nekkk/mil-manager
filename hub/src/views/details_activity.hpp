#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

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

    void refreshGameBuild(bool searching);

    std::string entryId_;
    std::size_t listener_ = 0;
    PillButton* actionButton_ = nullptr;
    ThemedLabel* statusLabel_ = nullptr;
    DownloadStage* stage_ = nullptr;  // lâmpada enchendo de luz, sobre a arte
    SlantBox* panel_ = nullptr;       // dados do pacote
    ThemedLabel* gameBuild_ = nullptr;  // build do jogo instalado (trapaças)
    std::vector<std::pair<std::string, brls::View*>> buildChips_;  // build -> etiqueta "Seu jogo"
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace hub
