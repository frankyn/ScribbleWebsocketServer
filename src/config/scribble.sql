DROP TABLE IF EXISTS `apps`;
CREATE TABLE `apps` (
  `id`      int(4) NOT NULL AUTO_INCREMENT,
  `name`    varchar(24),
  `channel` varchar(24),
  `script`  text,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB AUTO_INCREMENT=490 DEFAULT CHARSET=latin1;

LOCK TABLES `apps` WRITE;
/*Sample Data: the script column holds plain Lua source*/
/*!40000 ALTER TABLE `apps` DISABLE KEYS */;
INSERT INTO `apps` VALUES (4,'ScribbleChat','scribblechat_channel','-- Heartbeats counted by onBeat. Kept across script reloads.
beats = beats or 0

function init()
end

-- The server calls onBeat on every heartbeat: once every beat_interval_ms
-- (1 second by default), whether or not clients connect.
function onBeat()
  beats = beats + 1
end

-- "/beats" replies to the sender alone with "beats N", so tests can see
-- that onBeat runs. Every other message goes to everyone else.
function onMessage(uid, msg)
  if msg == "/beats" then
    sendTo(uid, "beats " .. beats)
    return
  end
  broadcast(uid, msg)
end

function onConnect(uid)
end

function onDisconnect(uid)
  broadcast(uid, "User disconnected")
end
');
/*!40000 ALTER TABLE `apps` ENABLE KEYS */;
UNLOCK TABLES;

