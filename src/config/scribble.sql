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
INSERT INTO `apps` VALUES (4,'ScribbleChat','scribblechat_channel','function init()
end

function onBeat()
end

function onMessage(uid, msg)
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

