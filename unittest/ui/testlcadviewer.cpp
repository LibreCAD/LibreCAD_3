#include <gtest/gtest.h>

#include <QString>

#include "lcadviewer.h"

using lc::ui::LCADViewer;

namespace {
const QString failureDetail = QStringLiteral("OpenGL version 2.1 is not available");
const QString xcbHint = QStringLiteral("QT_QPA_PLATFORM=xcb");
}

TEST(LcadViewerGlInitialization, FailureMessageOnWaylandIncludesCauseAndXcbHint) {
    for (const QString& platform : {QStringLiteral("wayland"), QStringLiteral("wayland-egl")}) {
        const QString message = LCADViewer::glInitializationFailureMessage(failureDetail, platform);

        EXPECT_TRUE(message.contains(failureDetail)) << platform.toStdString();
        EXPECT_TRUE(message.contains(xcbHint)) << platform.toStdString();
    }
}

// The hint is about leaving Wayland, so it is noise on every other platform.
TEST(LcadViewerGlInitialization, FailureMessageElsewhereOmitsXcbHint) {
    for (const QString& platform : {QStringLiteral("xcb"), QStringLiteral("windows"), QStringLiteral("cocoa"),
                                   QStringLiteral("offscreen"), QString()}) {
        const QString message = LCADViewer::glInitializationFailureMessage(failureDetail, platform);

        EXPECT_TRUE(message.contains(failureDetail)) << platform.toStdString();
        EXPECT_FALSE(message.contains(xcbHint)) << platform.toStdString();
    }
}

TEST(LcadViewerGlInitialization, FailureMessageWithoutDetailStillExplainsFailure) {
    for (const QString& platform : {QStringLiteral("wayland"), QStringLiteral("xcb")}) {
        const QString message = LCADViewer::glInitializationFailureMessage(QString(), platform);

        EXPECT_FALSE(message.trimmed().isEmpty()) << platform.toStdString();
    }
}
