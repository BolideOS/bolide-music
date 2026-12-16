/*
 * Copyright (C) 2026 BolideOS contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include <asteroidapp.h>

#include "musicclient.h"
#include "musiclibrary.h"
#include "musictransport.h"

#include <QGuiApplication>
#include <QQmlContext>
#include <QQuickView>
#include <QScopedPointer>
#include <QScreen>
#include <QStyleHints>
#include <QUrl>
#include <QtGlobal>

// The same sequence as AsteroidApp::main(), plus the raised start-drag
// distance the other BolideOS apps use so a thumb tap is not turned into a
// drag. The window only lists the songs and drives the music service
// (bolide-music-service); the shell closes this window when the display turns
// off, and the music goes on.
int main(int argc, char *argv[])
{
    QScopedPointer<QGuiApplication> app(AsteroidApp::application(argc, argv));
    const QSize screen = app->primaryScreen()->size();
    app->styleHints()->setStartDragDistance(
        qBound(16, qRound(qMin(screen.width(), screen.height()) * 0.055), 20));

    MusicLibrary library;
    MusicClient client(new DBusMusicTransport());
    library.refresh();

    QScopedPointer<QQuickView> view(AsteroidApp::createView());
    QQmlContext *context = view->rootContext();
    context->setContextProperty(QStringLiteral("musicLibrary"), &library);
    context->setContextProperty(QStringLiteral("musicClient"), &client);
    view->setSource(QUrl(QStringLiteral("qrc:/main.qml")));
    view->resize(screen);
    view->show();
    return app->exec();
}
