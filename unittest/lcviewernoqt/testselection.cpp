#include <gtest/gtest.h>
#include "documentcanvas.h"
#include <cad/storage/documentimpl.h>
#include <cad/storage/storagemanagerimpl.h>

#include <cad/operations/entitybuilder.h>
#include <cad/operations/documentoperation.h>
#include <cad/meta/layer.h>
#include <cad/operations/layerops.h>
#include <cad/primitive/line.h>
#include <cad/primitive/image.h>
#include "drawitems/lcvdrawitem.h"
#include "drawables/lccursor.h"
#include "drawables/tempentities.h"
#include "events/snappointevent.h"
#include "managers/dragmanager.h"
#include "managers/snapmanagerimpl.h"

TEST(SelectionTest, PicksTiltedLineInCanvasPlane) {
    using lc::geo::Coordinate;
    auto document = std::make_shared<lc::storage::DocumentImpl>(std::make_shared<lc::storage::StorageManagerImpl>());
    auto line = std::make_shared<lc::entity::Line>(Coordinate(0, 0, 0), Coordinate(10, 0, 100), document->layerByName("0"));
    document->insertEntity(line);
    auto canvas = std::make_shared<lc::viewer::DocumentCanvas>(document);
    canvas->selectPoint(8, 0);
    ASSERT_EQ(canvas->selectedDrawables().size(), 1u);
    EXPECT_EQ(canvas->selectedDrawables().front()->entity(), line);
}

TEST(SelectionTest, PicksTiltedImageInCanvasPlane) {
    using lc::geo::Coordinate;
    auto document = std::make_shared<lc::storage::DocumentImpl>(std::make_shared<lc::storage::StorageManagerImpl>());
    auto image = std::make_shared<lc::entity::Image>("image", Coordinate(0, 0, 0), Coordinate(1, 0, 10),
        Coordinate(0, 1, 0), 10, 10, 50, 50, 0, document->layerByName("0"));
    document->insertEntity(image);
    auto canvas = std::make_shared<lc::viewer::DocumentCanvas>(document);
    canvas->selectPoint(8, 0);
    ASSERT_EQ(canvas->selectedDrawables().size(), 1u);
    EXPECT_EQ(canvas->selectedDrawables().front()->entity(), image);
}

TEST(SelectionTest, SnapsToTiltedLineEndpointInCanvasPlane) {
    using lc::geo::Coordinate;
    auto document = std::make_shared<lc::storage::DocumentImpl>(std::make_shared<lc::storage::StorageManagerImpl>());
    document->insertEntity(std::make_shared<lc::entity::Line>(Coordinate(0, 0, 0), Coordinate(10, 0, 100), document->layerByName("0")));
    auto canvas = std::make_shared<lc::viewer::DocumentCanvas>(document);
    lc::viewer::manager::SnapManagerImpl snap(canvas, nullptr, 10);
    snap.setMiddleSnappable(true);
    struct Capture : Nano::Observer {
        Coordinate value;
        void receive(const lc::viewer::event::SnapPointEvent& event) { value = event.snapPoint(); }
    } capture;
    snap.snapPointEvents().connect<Capture, &Capture::receive>(capture);
    snap.setDeviceLocation(1, 2);
    EXPECT_EQ(capture.value, Coordinate(0, 0, 0));
}

TEST(SelectionTest, SnapsToTiltedImageCornerInCanvasPlane) {
    using lc::geo::Coordinate;
    auto document = std::make_shared<lc::storage::DocumentImpl>(std::make_shared<lc::storage::StorageManagerImpl>());
    document->insertEntity(std::make_shared<lc::entity::Image>("image", Coordinate(0, 0, 0), Coordinate(1, 0, 10),
        Coordinate(0, 1, 0), 10, 10, 50, 50, 0, document->layerByName("0")));
    auto canvas = std::make_shared<lc::viewer::DocumentCanvas>(document);
    lc::viewer::manager::SnapManagerImpl snap(canvas, nullptr, 10);
    snap.setMiddleSnappable(true);
    struct Capture : Nano::Observer {
        Coordinate value;
        void receive(const lc::viewer::event::SnapPointEvent& event) { value = event.snapPoint(); }
    } capture;
    snap.snapPointEvents().connect<Capture, &Capture::receive>(capture);
    snap.setDeviceLocation(2, 1);
    EXPECT_EQ(capture.value, Coordinate(0, 0, 0));
}

TEST(SelectionTest, GripDragKeepsDraggedAndOtherSelectedEntities) {
    using lc::geo::Coordinate;
    auto document = std::make_shared<lc::storage::DocumentImpl>(std::make_shared<lc::storage::StorageManagerImpl>());
    auto layer = document->layerByName("0");
    auto line = std::make_shared<lc::entity::Line>(Coordinate(0, 0), Coordinate(10, 0), layer);
    auto other = std::make_shared<lc::entity::Line>(Coordinate(30, 0), Coordinate(40, 0), layer);
    document->insertEntity(line);
    document->insertEntity(other);
    auto canvas = std::make_shared<lc::viewer::DocumentCanvas>(document);
    canvas->selectEntity(line);
    canvas->selectEntity(other);
    auto cursor = std::make_shared<lc::viewer::drawable::Cursor>(10, canvas, lc::Color(), lc::Color());
    auto temporary = std::make_shared<lc::viewer::drawable::TempEntities>(canvas);
    lc::viewer::manager::DragManager drag(canvas, cursor, temporary, 10);
    cursor->onSnapPointEvent(lc::viewer::event::SnapPointEvent(Coordinate(0, 0)));
    drag.onMouseMove();
    drag.onMousePress();
    ASSERT_TRUE(drag.entityDragged());
    cursor->onSnapPointEvent(lc::viewer::event::SnapPointEvent(Coordinate(0, 5)));
    drag.onMouseMove();
    drag.onMouseRelease();
    const auto selected = canvas->selectedEntities();
    ASSERT_EQ(selected.asVector().size(), 2u);
    const auto moved = std::dynamic_pointer_cast<const lc::entity::Line>(document->entityByID(line->id()));
    ASSERT_TRUE(moved);
    EXPECT_EQ(moved->start(), Coordinate(0, 5));
    EXPECT_EQ(selected.entityByID(line->id()), moved);
    EXPECT_EQ(selected.entityByID(other->id()), other);
}

TEST(SelectionTest, MutatorsNotifyObservers) {
    auto document = std::make_shared<lc::storage::DocumentImpl>(
        std::make_shared<lc::storage::StorageManagerImpl>());
    auto canvas = std::make_shared<lc::viewer::DocumentCanvas>(document);
    auto builder = std::make_shared<lc::operation::EntityBuilder>(document);
    builder->appendEntity(std::make_shared<lc::entity::Line>(
        lc::geo::Coordinate(0, 0), lc::geo::Coordinate(0, 10), document->layerByName("0")));
    builder->execute();
    struct Counter : Nano::Observer {
        int count = 0;
        void changed() { ++count; }
    } counter;
    canvas->selectionChanged().connect<Counter, &Counter::changed>(counter);
    canvas->selectAll();
    EXPECT_EQ(canvas->selectedEntities().asVector().size(), 1u);
    EXPECT_EQ(counter.count, 1);
    canvas->removeSelection();
    EXPECT_TRUE(canvas->selectedEntities().asVector().empty());
    EXPECT_EQ(counter.count, 2);
    canvas->inverseSelection();
    EXPECT_EQ(canvas->selectedEntities().asVector().size(), 1u);
    EXPECT_EQ(counter.count, 3);
}

TEST(SelectionTest, NormalSelection) {
    auto storageManager = std::make_shared<lc::storage::StorageManagerImpl>();
    auto document = std::make_shared<lc::storage::DocumentImpl>(storageManager);
    auto docCanvas = std::make_shared<lc::viewer::DocumentCanvas>(document);

    auto layer = std::make_shared<lc::meta::Layer>();
    std::shared_ptr<lc::operation::AddLayer> al = std::make_shared<lc::operation::AddLayer>(document, layer);
    al->execute();

    auto builder = std::make_shared<lc::operation::EntityBuilder>(document);
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(0,0,0), lc::geo::Coordinate(0, 10, 0), layer));
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(10,0,0), lc::geo::Coordinate(10, 10, 0), layer));
    builder->execute();

    docCanvas->makeSelection(0, 0, 5, 10, true);
    docCanvas->closeSelection();

    EXPECT_EQ(1, docCanvas->selectedDrawables().size());

    unsigned int i = 0;

    docCanvas->entityContainer().each<const lc::entity::CADEntity>([&](lc::entity::CADEntity_CSPtr di) {
        if(docCanvas->getDrawable(di)->selected()) {
            i++;
        }
    });

    EXPECT_TRUE(i == docCanvas->selectedDrawables().size());
}

TEST(SelectionTest, IntersectionSelection) {
    auto storageManager = std::make_shared<lc::storage::StorageManagerImpl>();
    auto document = std::make_shared<lc::storage::DocumentImpl>(storageManager);
    auto docCanvas = std::make_shared<lc::viewer::DocumentCanvas>(document);

    auto layer = std::make_shared<lc::meta::Layer>();
    std::shared_ptr<lc::operation::AddLayer> al = std::make_shared<lc::operation::AddLayer>(document, layer);
    al->execute();

    auto builder = std::make_shared<lc::operation::EntityBuilder>(document);
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(0,0,0), lc::geo::Coordinate(0, 10, 0), layer));
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(10,0,0), lc::geo::Coordinate(10, 10, 0), layer));
    builder->execute();

    docCanvas->makeSelection(0, 0, 5, 5, false);
    docCanvas->closeSelection();

    EXPECT_EQ(1, docCanvas->selectedDrawables().size());

    unsigned int i = 0;

    docCanvas->entityContainer().each<const lc::entity::CADEntity>([&](lc::entity::CADEntity_CSPtr di) {
        if(docCanvas->getDrawable(di)->selected()) {
            i++;
        }
    });

    EXPECT_TRUE(i == docCanvas->selectedDrawables().size());
}

TEST(SelectionTest, AddToSelection) {
    auto storageManager = std::make_shared<lc::storage::StorageManagerImpl>();
    auto document = std::make_shared<lc::storage::DocumentImpl>(storageManager);
    auto docCanvas = std::make_shared<lc::viewer::DocumentCanvas>(document);

    auto layer = std::make_shared<lc::meta::Layer>();
    std::shared_ptr<lc::operation::AddLayer> al = std::make_shared<lc::operation::AddLayer>(document, layer);
    al->execute();

    auto builder = std::make_shared<lc::operation::EntityBuilder>(document);
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(0,0,0), lc::geo::Coordinate(0, 10, 0), layer));
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(10,0,0), lc::geo::Coordinate(10, 10, 0), layer));
    builder->execute();

    docCanvas->makeSelection(0, 0, 1, 1, false);
    docCanvas->closeSelection();

    docCanvas->makeSelection(9, 0, 1, 1, false);
    docCanvas->closeSelection();

    EXPECT_EQ(2, docCanvas->selectedDrawables().size());

    unsigned int i = 0;

    docCanvas->entityContainer().each<const lc::entity::CADEntity>([&](lc::entity::CADEntity_CSPtr di) {
        if(docCanvas->getDrawable(di)->selected()) {
            i++;
        }
    });

    EXPECT_TRUE(i == docCanvas->selectedDrawables().size());
}

TEST(SelectionTest, Reselect) {
    auto storageManager = std::make_shared<lc::storage::StorageManagerImpl>();
    auto document = std::make_shared<lc::storage::DocumentImpl>(storageManager);
    auto docCanvas = std::make_shared<lc::viewer::DocumentCanvas>(document);

    auto layer = std::make_shared<lc::meta::Layer>();
    std::shared_ptr<lc::operation::AddLayer> al = std::make_shared<lc::operation::AddLayer>(document, layer);
    al->execute();

    auto builder = std::make_shared<lc::operation::EntityBuilder>(document);
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(0,0,0), lc::geo::Coordinate(0, 10, 0), layer));
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(10,0,0), lc::geo::Coordinate(10, 10, 0), layer));
    builder->execute();

    docCanvas->makeSelection(0, 0, 10, 1, false);
    docCanvas->closeSelection();

    docCanvas->makeSelection(9, 0, 1, 1, false);
    docCanvas->closeSelection();

    EXPECT_EQ(1, docCanvas->selectedDrawables().size());

    unsigned int i = 0;

    docCanvas->entityContainer().each<const lc::entity::CADEntity>([&](lc::entity::CADEntity_CSPtr di) {
        if(docCanvas->getDrawable(di)->selected()) {
            i++;
        }
    });

    EXPECT_TRUE(i == docCanvas->selectedDrawables().size());
}

TEST(SelectionTest, ClearSelection) {
    auto storageManager = std::make_shared<lc::storage::StorageManagerImpl>();
    auto document = std::make_shared<lc::storage::DocumentImpl>(storageManager);
    auto docCanvas = std::make_shared<lc::viewer::DocumentCanvas>(document);

    auto layer = std::make_shared<lc::meta::Layer>();
    std::shared_ptr<lc::operation::AddLayer> al = std::make_shared<lc::operation::AddLayer>(document, layer);
    al->execute();

    auto builder = std::make_shared<lc::operation::EntityBuilder>(document);
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(0,0,0), lc::geo::Coordinate(0, 10, 0), layer));
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(10,0,0), lc::geo::Coordinate(10, 10, 0), layer));
    builder->execute();

    docCanvas->makeSelection(0, 0, 1, 1, false);
    docCanvas->closeSelection();

    docCanvas->makeSelection(9, 0, 1, 1, false);
    docCanvas->closeSelection();

    EXPECT_EQ(2, docCanvas->selectedDrawables().size());

    unsigned int i = 0;

    docCanvas->entityContainer().each<const lc::entity::CADEntity>([&](lc::entity::CADEntity_CSPtr di) {
        if(docCanvas->getDrawable(di)->selected()) {
            i++;
        }
    });

    EXPECT_TRUE(i == docCanvas->selectedDrawables().size());
}

TEST(SelectionTest, Deselect) {
    auto storageManager = std::make_shared<lc::storage::StorageManagerImpl>();
    auto document = std::make_shared<lc::storage::DocumentImpl>(storageManager);
    auto docCanvas = std::make_shared<lc::viewer::DocumentCanvas>(document);

    auto layer = std::make_shared<lc::meta::Layer>();
    std::shared_ptr<lc::operation::AddLayer> al = std::make_shared<lc::operation::AddLayer>(document, layer);
    al->execute();

    auto builder = std::make_shared<lc::operation::EntityBuilder>(document);
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(0,0,0), lc::geo::Coordinate(0, 10, 0), layer));
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(10,0,0), lc::geo::Coordinate(10, 10, 0), layer));
    builder->execute();

    docCanvas->makeSelection(0, 0, 1, 1, false);
    docCanvas->makeSelection(-1, -1, 0, 0, false);
    docCanvas->closeSelection();

    EXPECT_EQ(0, docCanvas->selectedDrawables().size());

    unsigned int i = 0;

    docCanvas->entityContainer().each<const lc::entity::CADEntity>([&](lc::entity::CADEntity_CSPtr di) {
        if(docCanvas->getDrawable(di)->selected()) {
            i++;
        }
    });

    EXPECT_TRUE(i == docCanvas->selectedDrawables().size());
}

TEST(SelectionTest, DeselectAddTo) {
    auto storageManager = std::make_shared<lc::storage::StorageManagerImpl>();
    auto document = std::make_shared<lc::storage::DocumentImpl>(storageManager);
    auto docCanvas = std::make_shared<lc::viewer::DocumentCanvas>(document);

    auto layer = std::make_shared<lc::meta::Layer>();
    std::shared_ptr<lc::operation::AddLayer> al = std::make_shared<lc::operation::AddLayer>(document, layer);
    al->execute();

    auto builder = std::make_shared<lc::operation::EntityBuilder>(document);
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(0,0,0), lc::geo::Coordinate(0, 10, 0), layer));
    builder->appendEntity(std::make_shared<lc::entity::Line>(lc::geo::Coordinate(10,0,0), lc::geo::Coordinate(10, 10, 0), layer));
    builder->execute();

    docCanvas->makeSelection(0, 0, 1, 1, false);
    docCanvas->closeSelection();

    docCanvas->makeSelection(9, 0, 1, 1, false);
    docCanvas->makeSelection(11, 0, 0, 0, false);
    docCanvas->closeSelection();

    EXPECT_EQ(1, docCanvas->selectedDrawables().size());

    unsigned int i = 0;

    docCanvas->entityContainer().each<const lc::entity::CADEntity>([&](lc::entity::CADEntity_CSPtr di) {
        if(docCanvas->getDrawable(di)->selected()) {
            i++;
        }
    });

    EXPECT_TRUE(i == docCanvas->selectedDrawables().size());
}
