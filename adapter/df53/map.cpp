#include "map.h"

#include "TileTypes.h"
#include "modules/Buildings.h"
#include "modules/Maps.h"
#include "modules/World.h"
#include "df/building_doorst.h"
#include "df/global_objects.h"
#include "df/map_block.h"
#include "df/world.h"

namespace fpp::df53 {

using namespace DFHack;

void observeMap(Session& session) {
    const auto& map = df::global::world->map;
    session.observe({map.region_x, map.region_y, map.region_z}, World::getAdventurer()->id);
}

static Tile readTile(const df::map_block& block, Coord pos) {
    const int x = pos.x & 15, y = pos.y & 15;
    if (block.designation[x][y].bits.flow_size) return {};
    const auto type = block.tiletype[x][y];
    Tile tile;
    using S = df::tiletype_shape;
    switch (tileShape(type)) {
    case S::EMPTY:
    case S::RAMP_TOP:
        tile.terrain.shape = Shape::empty;
        break;
    case S::WALL:
        tile.terrain.shape = Shape::wall;
        break;
    case S::FLOOR:
    case S::PEBBLES:
        tile.terrain.shape = Shape::floor;
        break;
    default:
        return {};
    }
    if (tile.terrain.shape != Shape::empty) {
        using M = df::tiletype_material;
        switch (tileMaterial(type)) {
        case M::SOIL:
        case M::GRASS_LIGHT:
        case M::GRASS_DARK:
        case M::GRASS_DRY:
        case M::GRASS_DEAD:
            tile.terrain.material = Material::soil;
            break;
        case M::STONE:
        case M::MINERAL:
        case M::LAVA_STONE:
        case M::FEATURE:
            tile.terrain.material = Material::stone;
            break;
        case M::CONSTRUCTION:
            break; // known shape, substrate not identified
        default:
            return {};
        }
    }
    const auto occupancy = block.occupancy[x][y].bits.building;
    if (occupancy == df::tile_building_occ::None) return tile;
    auto* b = Buildings::findAtTile(df::coord(pos.x, pos.y, pos.z));
    if (!b || !b->flags.bits.exists || b->flags.bits.almost_deleted ||
        b->getBuildStage() != b->getMaxBuildStage())
        return {};
    if (occupancy == df::tile_building_occ::Passable &&
        (b->getType() == df::building_type::Table || b->getType() == df::building_type::Chair ||
         b->getType() == df::building_type::Bed))
        return tile;
    auto* door = virtual_cast<df::building_doorst>(b);
    if (!door || door->x1 != door->x2 || door->y1 != door->y2) return {};
    tile.closed = door->door_flags.bits.closed != 0;
    return tile;
}

VisibleScene captureMap(Session& session, Coord player) {
    const auto& map = df::global::world->map;
    return session.capture(
        player, {map.x_count, map.y_count, map.z_count},
        [](int bx, int by, int z) { return Maps::getBlock(bx, by, z); }, readTile);
}

} // namespace fpp::df53
